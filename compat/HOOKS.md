# Hooks: what each modem needed from the rest of the program

**A record (S4f, 2026-12-03).** Every modem is modernised and reaches the
world only through its `ModemContext`; RSID and SigID through a
`ListenerContext` (`host/listener.h`). The shim (`compat/shim.cxx`,
`compat/shim_c.cxx`), the hook sink (`compat/hooksink.h`), the bridge
(`compat/bridge.h`), the stand-in headers in `compat/include/` but
`tcidigi_version.h`, and `tools/hooks_report.sh` are gone. What follows is
how it was found, kept for the reasons it gives. `modem_decode` still
prints its counts under the hook names (`tools/decode_sink.cxx`).

Every function and global variable the modem code calls or reads that is **not**
modem or DSP code: the UI and the program around it (fldigi's, which the
engine has to replace). This is the input to the engine interface design.
Counted from the object files (`nm -u` against `compat/shim.cxx`) plus the stand-in headers in
`compat/include/` (method: `tools/hooks_report.sh build <modem dir>...`); `compat/shim.cxx` has one stub for each, and `modem_decode -v`
prints how often each hook was called.

Counts of new hooks (functions and globals not needed by an earlier modem in this list):

| Modem | New hooks | Notes |
|---|---|---|
| PSK | 34 | the baseline; includes the globals `progdefaults`, `progStatus`, `active_modem`, `wf`, `trx_state`, `cbq`, `bHistory`, `mode_info`, `TXscard`, `debug::*` |
| MT63 | 0 (+1 stub-header call) (0 since S4b) | `Fl::awake`. Modernised in S4b: none |
| DominoEX | 3 (+1 header) (0 since S4b) | `put_sec_char`, `set_scope`, `set_video`; `tcidigi_version.h`. Modernised in S4b: none (the version header stays, for the default secondary text) |
| Throb | 0 (0 since S4b) | Modernised in S4b: none |
| NAVTEX / SITOR-B | 5 (+4 stub headers) (0 since S4b) | `start_tx`, `QsoHelper` (3 members), `powerDensityMaximum`. Modernised in S4b: none, and the stub headers are gone |
| SCAMP | 0 (+2) (0 since S4b) | `redraw_marker`, `Viewer.h` contents; needs RTTY built. Modernised in S4b: none, and RTTY not needed |
| RTTY | 20 (0 since S4b) | keying outputs, `Cserial`, `MilliSleep`, `set_zdata`, `bHighSpeed`; plus SYNOP. Modernised in S4b: none |
| MFSK | 3 + image-row (3) (0 since S4b) | `activate_mfsk_image_item`, `qrunner::flush` (REQ_FLUSH), `PicsDir`; pictures leave through `put_image_start/row/end`; `mfsk-pic.cxx` replaced. Modernised in S4b: none; pictures leave through its event sink (`qrunner::flush` stayed for WEFAX until its S4b, and is gone) |
| Olivia | 2 (0 since S4b) | `set_olivia_tab_widgets` (also sets the FEC integration depth), `put_MODEstatus(const char *, ...)`. Modernised in S4b: none (RSID still calls the tab hook) |
| Contestia | 1 (0 since S4b) | `set_contestia_tab_widgets` (same). Modernised in S4b: none (RSID still calls the tab hook) |
| THOR | 2 + image-row (0 since S4b) | `activate_thor_image_item`, `AvatarDir`; `thor-pic.cxx` replaced; pictures and avatars leave through the image-row hooks. Modernised in S4b: none; pictures and avatars leave through its event sink (`AvatarDir` stayed for IFKP until IFKP's S4b, and is gone) |
| CW | 22 (0 since S4b) | hardware keying no-ops (WinKeyer, nanoIO, KY/ICOM/Yaesu CAT, FLRIG), settings-tab widgets, `set_CWwpm`, `put_cwRcvWPM`, `set_scope_xaxis_1`, `zmsec`, `push2talk`, `configuration::BaudRate`. Modernised in S4b: none; the keying, the viewer and their stand-ins are gone, the measured speed leaves through its event sink (`cw_speed`) |
| RSID | 11 | `notify_rsid(_eot)`, `init_modem(_squelch)` (the rsid event), `toggleRSID`, `note_qrg`, `set_rtty/dominoex_tab_widgets`, `rsid_eot_squelch`, `pskmail_notify_rsid`, `bcast_rsid_kiss_frame`, `data_io_enabled`; `notify.h` stand-in |
| SigID | 1 | `note_sigid` (the sigid event) |
| Packet | not built | see below |
| Hell | 3 (+1 stub header) (0 since S4b) | `put_rx_data` (the received column: image-row of kind Hell), `FHdisp` (`Raster::set_marquee`), `sldrHellBW`; `FL/Fl_Value_Slider.H` stand-in. Hooks of Group C live in `compat/shim_c.cxx`. Modernised in S4b: none; the columns leave through its event sink (`image_start_kind`, `image_row_grey`), and the three hooks and the stand-in header are gone |
| FSQ | 9 + message (0 since S4b) | `display_fsq_rx_text`, `display_fsq_mon_text`, `write_fsq_que`, `fsq_que_clear`, `btn_SELCAL`/`enableSELCAL`, `zdate`/`ztime`/`zshowtime`, `TempDir`; the protocol's requests leave as `message` events (`proto_message`); `fsq-pic.cxx` replaced; heard list kept in the modem (`fsq_station.cxx`). Modernised in S4b: none; the protocol's requests, the heard list, the FSQ pane's lines and pictures leave through its event sink, the monitor text as styled receive text |
| IFKP | 3 (0 since S4b) | `activate_ifkp_image_item`, `btnOffsetOn`/`ctrl_freq_offset` (test-signal offset, never on); kept fldigi's heard list for the program (`modems/ifkp/ifkp_station.cxx`, the code FSQ used) and `message`; `ifkp-pic.cxx` replaced; `re.h` came with the `fl_digi.h` stand-in, as in fldigi. Modernised in S4b: none; the heard list is the modem's own, pictures and avatars leave through its event sink, and the three hooks, `zdate`/`ztime`, `TempDir`, `AvatarDir`, `ifkp_station.cxx` and `re.h` in `fl_digi.h` are gone |
| WEFAX | 2 + image rows (0 since S4b) | `activate_wefax_image_item`, `cQsoRec` (stand-in in `logbook.h`); the `wefax_pic` class (fldigi's FLTK fax windows) is a new headless `wefax-pic.cxx`; fax lines leave as image rows of kind fax; `wefax-pic.h` uses the widget stand-ins. Modernised in S4b: none; fax lines, the picture's end and the log record leave through its event sink, and the hook, `wefax-pic.h`, `logbook.h`, `start_tx`, `qrunner::flush` and the file-based picture sending are gone |
| JTTY | 0 (new, S6a) | Not an fldigi modem: a C++ port of WSJT-X's JTTY (`lib/jtty/`, tag in `jtty_codec.h`), written to the modernised pattern from the start. It calls no hook; text, messages and signal-browser rows leave through its event sink |

Since S4c (2026-12-03) fldigi's `modem` class (`modems/base/modem.{h,cxx}`,
from fldigi's `trx/modem.cxx`) and `active_modem` are gone: no modem derived
from the class any more. With them went the hooks and globals only the class
still used, and stand-ins nothing used: `set_scope_mode`,
`center_rxfilt_at_track`, `trx_xmit_wfall_queue`, `pskmail_notify_s2n`,
`start_deadman`/`stop_deadman`, `MilliSleep`, `put_MODEstatus(trx_mode)`,
`psk_browser_keeps_text`, `waterfall::powerDensityMaximum` (the bridge's
`Spectrum::peak` does it), `debug::elog`, `bHistory`, `bHighSpeed`,
`PERFORM_CPS_TEST`, `RXscard`, the test-signal, IMD and signal-browser
widgets, the `trx_*` loop declarations, the hook sink's `mode_status` and
`tx_audio`, and the headers `rxmon.h`, `testsigs.h`, `test_signal.h`,
`fileselect.h`, `plot_xy.h` and `FTextRXTX.h`. Their slots in
`modem_decode -v`'s hook counts are "-". The table above is the record of
what each modem needed before it was modernised; what the shim kept for
RSID, SigID and the bridge went in S4f.

## Changes to copied fldigi source

Every place where a file copied from fldigi differs from the original. Each
is marked `SimpleDigi:` in a comment at the change.

| File | Change | Why |
|---|---|---|
| `modems/olivia/jalocha/pj_mfsk.h` (`MFSK_Demodulator`) | spectrum bins outside `0..SpectraLen-1` read as zero energy (`BinEnergy`) | the decode window plus sync margin runs past the last FFT bin when the signal sits high in the band (OLIVIA-8/2K at 2125 Hz): fldigi reads past the array, and the text printed varied from run to run |
| `modems/rsid/rsid.cxx` (`cRsId::assigned`) | a fixed Olivia or Contestia mode sends its own code, from the tables; only OLIVIA and CONTESTIA read `oliviatones`/`oliviabw` (`contestia...`) | fldigi's fixed modes wrote their tones and bandwidth into those settings when made, so the settings always named the mode; the modernised modems (S4b) do not write settings, and RSID sent Cont-8/500's code for Cont-16/500 |
| `modems/mt63/dsp.h` (`dspSeq::EnsureSpace`) | the new buffer is zeroed (`new type[n]()`) | fldigi leaves it uninitialised and the MT63 receiver reads part of it before writing it. A fresh process gets zeroed memory, so `modem_decode` never showed it; in the engine, after another modem had run, MT63 decoded nothing (Windows CI). To check a modem for this: make `malloc` return memory filled with 0xFF and compare the decode |
| `modems/olivia/jalocha/pj_mfsk.h` (`MFSK_Receiver::ProcessSymbol`) | the noise estimate read after the last block phase wraps to row 0 | fldigi reads one row past the end of `SyncNoiseEnergy` there |
| `modems/feld/feld.cxx` (`feld::rx`, `feld::FSKH_rx`) | `put_rx_data` is called once a received column (since S4b a member that sends the column to the modem's event sink) | fldigi called it `HellRcvWidth` times (1 to 4) to draw the picture wider; that is the display's choice, and the engine sends each column once |
| `modems/feld/feld.cxx` (`feld::rx_column_len`) | the column height setting (`HellRcvHeight`) is kept to 1 to 42 pixels | fldigi used it as it was, and a height above 42 wrote past the end of the column buffer (`col_data`, 84 values) |
| `modems/fsq/fsq.cxx` | the modem keys nothing and touches no files on a remote station's word: replies (`reply`, `delayed_reply`), alerts, '#' (save a message) and '+' (send a file) become `message` events; fldigi's transmit queue, FLTK timers, sounder thread and `bitmaps.cxx` are gone; heard-list aging runs from `rx_process`; no heard/audit log files (since S4b; before, only when the host set `TempDir`); the sounder is gone (since S4b); '>' and '<' change the modem's own speed, not the setting `fsqbaud` (since S4b); received characters go to `put_rx_char` once (not also to the FSQ pane when "directed" is off) | fldigi's FSQ transmitted answers to remote stations by itself, read and wrote files in its temp folder named by them, and wrote two log files by default; in the engine transmit belongs to the host behind its lock, and file access to the host |
| `modems/mfsk/mfsk.cxx` (`tx_process`, data state), `modems/ifkp/ifkp.cxx` (`tx_process`) (S4g) | a picture waiting is sent before a character is taken from the text | fldigi took a character first and dropped it when the picture began, and with it the end of the text (ETX): text lost its first letter, and a host that ends a transmission when the text runs out never ended one that began with a picture |
| `modems/ifkp/ifkp.cxx` | the avatar picker (FLTK picture with a file dialog: `load_default_ifkp_image`, `select_ifkp_avatar`, `init_def_ifkp_avatar`) removed; so is `m_ifkp_send_avatar`, which loaded the avatar from a file (since S4b: the host hands it to `send_avatar()`, and a null one sends Tux); no heard/audit log files (since S4b; before, only when the host set `TempDir`); a picture or avatar is sent when the host hands it over after `tx_init()`, not by starting a transmission (`start_tx`) | the picker is UI; files are the host's; transmit belongs to the host |
| `modems/wefax/wefax.cxx` (`wefax::qso_rec_save`) | the record of a received fax is a `wefax.log` message event instead of a logbook entry and an ADIF file write | the engine has no logbook |
| `modems/wefax/wefax.cxx` (S4b) | the XML-RPC paths (the queue of received pictures, `send_image` from a file, the transmit queue's `start_tx`) are gone; the input filter setting out of range is clamped in a local, not written back; an `lpm` index out of range gives 120 (fldigi read past its table) | the engine's host does what XML-RPC did; a modem must not write settings or read past an array |
| `modems/wefax/wefax.cxx` (`tx_process`, `trx_do_next`, `current_time`) | transmit with no picture set ends at once and sends nothing; the picture is forgotten after each transmission; the `exit()` on an inconsistent row ends the picture instead; the `abort()` when `clock_gettime` fails falls back to `time()`; the transmit picture members are initialised | fldigi reached `exit()` part way through the APT tones when asked to transmit with no picture (found by S2b's transmit tests): a modem must not end the engine |

Not copies, so not listed as changes: `modems/mfsk/mfsk-pic.cxx`,
`modems/thor/thor-pic.cxx` and `modems/wefax/wefax-pic.cxx` (new headless files that replace fldigi's FLTK picture
windows of the same names; see MFSK and THOR).

## Transmit text: ETX once, then NODATA

`get_tx_char()` gives the text, then `GET_TX_CHAR_ETX` once, then `GET_TX_CHAR_NODATA`,
as fldigi's transmit queue does. NAVTEX's `process_tx` reads until NODATA: when the
shim returned ETX for ever, it appended to a string without end (2026-12-01, tens of
GB until the kernel killed `modem_decode`). `modem_decode` also caps transmitted audio
(`-maxtx`, default 300 s), received text (`-maxtext`, default 4 MB), the scanner's
per-channel text (64 kB), calls for text after its end, and `-tail`/`-lead` (600 s);
hitting a cap exits with status 3 and says which. Every ctest has a TIMEOUT.

## Services the engine must provide (not hooks the modem calls out to)

- **Spectrum service** (`waterfall` in the PoC): `sig_data`, `powerDensity(f, bw)`, `powerDensityMaximum`, `Pwr(i)`, `Carrier()`, `Reverse()`, `USB()`, `rfcarrier()`. The modems use it for squelch, AFC and signal search. It is computed from the 8 kHz input with an 8192-point FFT. Since S4e (2026-12-03) it is the host's own `simpledigi::AudioSpectrum` (`host/audio_spectrum.{h,cxx}`, the same arithmetic): the engine has one for the audio its decoders share, `modem_decode` its own. The shim's `waterfall` stand-in, the global `wf`, `compat/include/waterfall.h` and the bridge's `global_spectrum()` are gone; `Carrier()` and `Reverse()` had no reader left, and RSID takes the sideband swap from the main modem's `get_reverse()` (the operator's reverse, swapped again on lower sideband, the same value).
- **Sample-rate conversion** to `modem->get_samplerate()` (11025 Hz for five DominoEX modes).
- **Receive loop order**: `rx_process(modem rate)`, then the spectrum.
- **`rx_init()` each time receiving starts**, after `init()` and `set_freq()`, as fldigi's receive loop (`trx.cxx`) does. Olivia sets its escape flag only there; without it the first characters depended on leftover memory.
- **A few seconds of trailing input** after the end of a recording, for long interleavers (MT63, MFSK64L/128L, Olivia, Contestia; the registry's `flush_s`). It must be quiet noise, not digital zero: on exact zeros Olivia's decoder divides 0 by 0. `modem_decode` feeds noise at about -100 dBFS from a fixed seed.
- **Settings**: `progdefaults` (the real defaults come from `configuration.h`'s `CONFIG_LIST`) and `progStatus`; the fields each modem reads are listed below. Since S4d (2026-12-03) neither exists: the host's `SettingsStore` (`host/settings_store.h`, the rows of `host/settings_table.inc`) holds the settings, and `configuration.h`, `status.h` and `squelch_status.h` are gone.
- **Transmit**: `get_tx_char()` supplies text, `TXscard->Write` takes audio; `put_echo_char` reports sent characters. In the engine both go through the sink (`HookSink::tx_char`, `HookSink::tx_audio`): the host supplies the text and takes the audio, and the shim keeps none (`docs/INTERFACE.md` section 4).

## Pictures: the image-row hooks

MFSK and THOR send and receive pictures (analog, one frequency per pixel).
fldigi draws them in FLTK windows; none of that code is here. Instead:

- `compat/include/picture.h` + `compat/picture.cxx`: a headless stand-in for
  fldigi's `picture` widget. It keeps the RGB buffer the modem writes with
  `pixel(data, pos)`; a receive picture (`rx_rows(true)`) reports
  - `put_image_start(width, height)` when a picture begins,
  - `put_image_row(row, width, rgb)` as soon as every byte of a row has been
    written (MFSK colour sends each row as its red, green and blue lines, so
    a row completes after its blue line),
  - `put_image_end(rows_received, height)` when the modem ends the picture
    (fldigi's `save_png` call), after reporting any part-written rows.

  These three are the engine's `image-row` event. The shim keeps the last
  picture; `modem_decode rx ... -image out.png|.pgm|.ppm` writes it.
- Sending: a picture comes from a binary PPM/PGM file (`read_pnm`) or from
  memory, in place of fldigi's image-file loading through FLTK.
  `send_picture(path, grey)` offers the file to each modem's headless picture
  code (a `picture_sender` each); the one whose modem is active sends it.
  `Fl_Shared_Image::get` (stand-in) loads PPM/PGM too, for THOR's avatar.
  `modem_decode tx ... -image in.ppm [-grey]` sends one before the text.
- `tests/image_check.py` (ctest `image_*`) sends a 40x30 test card and checks it
  comes back row by row.

Since S4b (2026-12-03) MFSK and THOR use none of this: they are modernised
modems. Each receives into its own `simpledigi::RxPicture`
(`modems/base/rx_picture.h`, the same buffer logic as `compat/picture.cxx`),
which reports `image_start`, `image_row` and `image_end` to the modem's event
sink; the bridge (`compat/bridge.cxx`, `ShimEvents`) passes those to the three
hooks above when the modem runs under the shim. A host hands a picture in
memory to `Modem::send_picture(rgb, w, h, grey)` after `tx_init()`;
`modem_decode tx -image` reads the file and does that.

Since WEFAX's S4b no modem uses the `picture` stand-in or the file-based
sending (`picture_sender`, `send_picture(path, grey)`, `Fl_Shared_Image`):
they are gone. `compat/picture.cxx` keeps `read_pnm`, which `modem_decode`
uses, and `picture.h` the three image-row hooks.

## MFSK

**Since S4b (2026-12-03) MFSK uses none of these.** It is a modernised modem
(`docs/MODERNISING.md`), and `modern_alone` links it with `ModemBase` and the
DSP library alone. Its settings are `MfskSettings`
(`modems/mfsk/mfsk_settings.h`); what fldigi kept in globals and statics (the
picture being received and the one being sent, the S/N history, the CW
interference counters) are members, so two MFSK decoders keep two pictures.
`mfsk-pic.cxx` is now members of the modem: `send_picture()` (the send
window's colour and grey buttons, for a picture in memory) and
`set_picture_speed()` (its speed button: 8, 4 or 2 samples a pixel), in
place of `mfsk_stage_picture` and `mfsk_set_tx_speed`; `mfsk_picture.h` is
gone. The received picture is no longer saved (`PicsDir`): whoever handles
the image events keeps it. Left out with the hooks: the mode status
(`put_MODEstatus`), the scope's mode, the "send picture" menu item, the
deadman, the UI flush after a picture, and the start at the sweet spot
(the host sets the carrier after `init()`). What is below describes the modem
as it was before.

The modem source (`mfsk.cxx`, `mfsk.h`) is unmodified. fldigi's `mfsk.cxx`
`#include`s `mfsk-pic.cxx`, which holds the picture windows (FLTK); SimpleDigi's
`modems/mfsk/mfsk-pic.cxx` is a **new file of the same name** (not a copy) that the
include finds instead. It keeps the receive path (pixels to the headless
`picture`), the send functions `pic_TxSendColor` / `pic_TxSendGrey` without
their buttons, `load_image` (now PPM/PGM), and adds `mfsk_stage_picture` and
`mfsk_set_tx_speed` (`mfsk_picture.h`) in place of the send window. Widget
globals (`picRxWin`, `btnpicTx*`, ...) are invisible stand-ins (`fltk_stub.h`).
Stand-in headers added: `FL/Fl.H`, `FL/Fl_Widget.H`, `FL/Fl_Double_Window.H`,
`FL/Fl_Button.H`, `FL/Fl_Shared_Image.H`, `fileselect.h`, `picture.h`.

New hooks: `activate_mfsk_image_item(bool)` (enables the "send picture" menu
item), `qrunner::flush()` (`REQ_FLUSH` after a picture is sent: waits for
queued UI calls; nothing is queued here), `PicsDir` (fldigi's folder for saved
pictures; the engine leaves saving to whoever handles image-row events), and
the three image-row hooks above (reached through `picture`).

Behaviour inherited from fldigi, not changed:
- Picture start timing is tuned only for MFSK16, 32, 64 and 128 (`recvchar`
  sets a per-mode delay after the `Pic:WxH;` header). In MFSK4, 8, 11, 22, 31
  and the L modes the received picture lands shifted sideways by a third of
  its width or more; the image test uses the four tuned modes.
- MFSK64L and MFSK128L (long interleave) print most of the text only after
  the signal ends: the registry gives them 6 s of trailing silence.

Functions and globals it needs from the shim (symbols the object files leave undefined):

- `_MilliSleep`
- `_PicsDir`
- `put_status(char const*, double, status_timeout)`
- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `stop_deadman()`
- `put_echo_char(unsigned int, int)`
- `start_deadman()`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `activate_mfsk_image_item(bool)`
- `start_tx()`
- `set_scope(double*, int, bool)`
- `qrunner::flush()`
- `_active_modem`
- `_cbq`
- `_mailclient`
- `_mailserver`
- `_progStatus`
- `_progdefaults`
- `_wf`
- (through `compat/picture.cxx`) `put_image_start(int, int)`, `put_image_row(int, int, unsigned char const*)`, `put_image_end(int, int)`

Settings read: `progStatus.afconoff`, `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.PSKsweetspot`, `progdefaults.Pskmails2nreport`, `progdefaults.SoftStart`, `progdefaults.StartAtSweetSpot`, `progdefaults.mfsk_avg`, `progdefaults.softMFSK`

## THOR

**Since S4b (2026-12-03) THOR uses none of these.** It is a modernised modem,
as MFSK (above): its settings are `ThorSettings`
(`modems/thor/thor_settings.h`), and the pictures, the avatar, the
secondary-channel and S/N state fldigi kept in statics are members.
`thor-pic.cxx` is members of the modem: `send_picture()` takes a picture in
memory of one of THOR's sizes (in place of `thor_send_picture` and
`thor_picture.h`, which are gone), and `send_avatar()` takes the 59 x 74
avatar (fldigi's macro loaded it from `thor_avatar_image_file` in `AvatarDir`,
so that setting is no longer read). The soft start THOR turns off before a
picture and at the end goes through the host's `TxAudio`
(`soft_start_cancel()`, `soft_stop_cancel()`; fldigi set `sig_start` and
`sig_stop` false). THOR's debug log goes to the event sink's `log`; fldigi
wrote it only with `progStatus.thordebug`, which no control sets, so it is
off (`ThorSettings::thordebug`, not a setting). Left out with
the hooks: the mode status, the scope's mode, the "send picture" menu item,
the deadman, the transmit-state check and the start at the sweet spot.
Inherited and kept: an avatar sent with `softTHOR` off is not received (the
stop tone before it gives the receiver time to read its header). What is
below describes the modem as it was before.

`thor.cxx`, `thor.h`, `thorvaricode.*` are unmodified. As with MFSK, `thor.cxx`
`#include`s `thor-pic.cxx`; SimpleDigi's `modems/thor/thor-pic.cxx` is a new
headless file of that name. It keeps: receiving pictures (`thor_showRxViewer`,
`thor_updateRxPic`) and avatars (`thor_clear_avatar`, `thor_update_avatar`, a
59 x 74 picture that THOR stations send as identification) into headless
`picture` buffers that report image-row events, with `thor_enableshift()` (fldigi:
"picture received, enable the correction controls") as the end of a picture;
sending through `thor_send_picture` (`thor_picture.h`) or `send_picture(path)`, in
one of THOR's sizes only (59x74, 120x150, 240x300, 160x120, 320x240, 640x480),
since fldigi's image scaling is FLTK code; the static members `thor::imageheader`,
`avatarheader`, `IMAGEspp` that fldigi defines in that file. Left out: the
manual phase and slant correction of a received picture and its raw-video
buffer, saving pictures, and the send window. THOR also has a secondary text
channel (`put_sec_char`, as DominoEX).

New hooks: `activate_thor_image_item(bool)`, `AvatarDir` (folder of avatar
files), and the image-row hooks. Stand-in header additions: `Fl_Group`,
`Fl_Shared_Image::get/data/d/release` (loads PPM/PGM).
The widget stand-in now remembers `show()`/`hide()`: `thor::send_image` sends only
while its send window is "visible".

Behaviour inherited from fldigi, not changed: the received picture lands in
place in THOR4, 5, 8, 44, 100, 25x4 and 50x2; in THORM, 11, 16, 22, 25, 32,
56 and 50x1 it starts late and lands shifted (THOR25 also stops after 24 of 74
rows). The picture starts on a sync tone after the `pic%X` header, and in those
modes the header is decoded after the tone has passed; fldigi's window offers a
manual phase correction for this, which was left out. THOR4 and THOR5 get 6 s
of trailing input (registry `flush_s`).

Functions and globals it needs from the shim (symbols the object files leave undefined):

- `_AvatarDir`
- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_Status2(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_sec_char(char)`
- `stop_deadman()`
- `put_echo_char(unsigned int, int)`
- `start_deadman()`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `activate_thor_image_item(bool)`
- `start_tx()`
- `set_scope(double*, int, bool)`
- `set_video(double*, int, bool)`
- `debug::log(debug::level_e, char const*, char const*, int, char const*, ...)`
- `debug::mask`
- `debug::level`
- `_active_modem`
- `_cbq`
- `_mailclient`
- `_mailserver`
- `_progStatus`
- `_progdefaults`
- `_trx_state`
- `_wf`
- (through `compat/picture.cxx`) the three image-row hooks

Settings read: `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progStatus.thordebug`, `progdefaults.PSKsweetspot`, `progdefaults.Pskmails2nreport`, `progdefaults.SoftStart`, `progdefaults.StartAtSweetSpot`, `progdefaults.THOR_BW`, `progdefaults.THOR_FILTER`, `progdefaults.THOR_PREAMBLE`, `progdefaults.THOR_RISETIME`, `progdefaults.THOR_SOFTBITS`, `progdefaults.THOR_SOFTSYMBOLS`, `progdefaults.THORsecText`, `progdefaults.ThorCWI`, `progdefaults.myCall`, `progdefaults.slowcpu`, `progdefaults.softTHOR`, `progdefaults.thor_avatar_image_file`

## CW

**Since S4b (2026-12-03) CW uses none of these.** It is a modernised modem
(`docs/MODERNISING.md`), and `modern_alone` links it with `ModemBase` and the
DSP library alone. Its settings are `CwSettings` (`modems/cw/cw_settings.h`,
which also says what fldigi's CW read and this one does not). fldigi's file
and function statics (the carrier the filter was built for, the filter
length, the word-space state, the keying edge, "first character") are
members; so is the Morse table (`cMorse`), which was one static table for the
program that each `init()` rewrote from the settings: each modem has its own,
built from the settings it was given. The detector's thresholds, which fldigi
wrote into the settings `CWupper` and `CWlower` at each sample, are members.
The measured receive speed leaves through the event sink (`cw_speed()`, which
the bridge hands to `put_cwRcvWPM`, the engine's `rx.cwSpeed`). The pretone
is the host's. Gone, with their hooks and stand-in headers (`winkeyer.h`,
`nanoIO.h`, `KYkeying.h`, `ICOMkeying.h`, `YAESUkeying.h`, `gpio_common.h`,
the settings-tab widgets, `Cserial`, `rigio`, `push2talk`'s use,
`configuration::BaudRate`, `zmsec`, `set_CWwpm`, `set_scope_xaxis_1`): every
kind of hardware keying below and its timing tests, the QSK signal fldigi put
on the right audio channel, the speed keys (`incWPM`, `decWPM`, `toggleWPM`,
which wrote `CWspeed`), and the multi-channel viewer `view_cw`, which ran only
while fldigi's viewer window or channel list was shown (`progStatus` here has
neither) and so never ran in SimpleDigi. The receive defect below is kept:
fixing it changes what is decoded, so it is a change of its own.

What fldigi's CW used, as it was brought in:

`cw.cxx`, `cw.h`, `view_cw.cxx` (multi-channel CW viewer), `view_cw.h` and the
existing `morse.cxx` are unmodified. Brought across: the decoder and the audio
tone keyer (`modem::ModulateXmtr`; `modem_decode tx CW` writes keyed tone).

**Left out: hardware keying.** fldigi can key a transmitter's CW key input
directly; none of these files were copied, and the functions `cw.cxx` calls are
no-op hooks in `compat/shim.cxx`, declared in stand-in headers of the same names:

| Left out | fldigi files | Stand-in |
|---|---|---|
| K1EL WinKeyer (serial) | `winkeyer.cxx` | `winkeyer.h`: `WK_send_char`, `WK_set_wpm`, `WK_reset_timing`, `WK_set_comp` |
| nanoIO (serial CW/FSK interface) | `nanoIO.cxx` | `nanoIO.h`: `use_nanoIO` (false), `set_nanoCW`, `set_nanoWPM`, `set_nano_dash2dot` |
| Navigator interface | `Nav.cxx` | (only RTTY calls it: `Nav_send_char`, `use_Nav`) |
| Kenwood/Elecraft, Icom, Yaesu CAT keying | `KYkeying.cxx`, `ICOMkeying.cxx`, `YAESUkeying.cxx` | `KYkeying.h`, `ICOMkeying.h`, `YAESUkeying.h`: `set_*keyer`, `*keyer_send_char` |
| keying through FLRIG | (in `flrig.cxx`) | `flrig_cwio_send_text` |
| GPIO key line (Raspberry Pi, libgpiod) | (in `cw.cxx`, `gpio_common.cxx`) | real `gpio_common.h`; compiled out (`USE_LIBGPIOD` unset) |
| DTR/RTS key line on a serial port, on the CAT or PTT port | (in `cw.cxx`: `cwio_key`, `cwio_ptt`, the `cwio` thread) | compiled, inert: the shim's dummy `Cserial` never opens, `push2talk` is null and only used when `CW_KEYLINE_on_ptt_port` is set |
| keying-timing calibration (PARIS test) and its dialog fields | (in `cw.cxx`) | widgets below; never called headless |

Settings-tab widgets CW writes to directly (`REQ(&Fl_Counter2::value, ...)`):
`cntCWbandwidth`, `cntcwsbandwidth`, `cntCW_WPM`, `cntr_nanoCW_WPM`,
`sldrCWxmtWPM`, `btn_cw_dtr_calibrate`, `cwio_test_result`,
`out_CATkeying_compensation`, `out_CATkeying_test_result`: invisible stand-ins
(`confdialog.h`) that keep the last value. Also `waterfall::Bandwidth(int)` (the
filter marker), `Fl::awake(callback)` (dropped), `set_CWwpm` (speed slider),
`put_cwRcvWPM` (received speed), `set_scope_xaxis_1` (the decoder threshold on the
scope), `zmsec` (wall-clock ms, calibration only), `configuration::BaudRate`
(fldigi's baud-rate table). `init()` starts the `cwio` keying thread, which waits
for characters to key on hardware and never gets any.

**Inherited receive defect, not changed:** the receive filter (`rx_FFTprocess`) is a
real band-pass FIR decimated by 10 (to 800 samples a second), and the decoder takes
`abs()` of those samples. A tone at or near a multiple of 400 Hz (800, 1200 Hz) is
then sampled at almost the same phase every time, so its level depends on that
phase or beats slowly, and element timing breaks: the corpus CW clip moved to 800 or
1200 Hz decodes as garbage, while at 1500 Hz and its own 2787 Hz it is right. A
complex mix to baseband before the envelope (the class has an unused `mixer()`)
would fix it. The modernisation (S4b) kept it, so that its reference could be
compared (the reference's 800 and 1200 Hz files show it); the fix is a change
of its own, with its own reference.

Functions and globals it needs from the shim (symbols the object files leave undefined):

- `Cserial::ClosePort()`
- `Cserial::Cserial()`
- `Cserial::OpenPort()`
- `Cserial::SetDTR(bool)`
- `Cserial::SetRTS(bool)`
- `Cserial::~Cserial()`
- `FTkeyer_send_char(int)`
- `ICOMkeyer_send_char(int)`
- `KYkeyer_send_char(int)`
- `WK_reset_timing()`
- `WK_send_char(int)`
- `WK_set_comp()`
- `WK_set_wpm()`
- `_MilliSleep`
- `_active_modem`
- `_bHighSpeed`
- `_bHistory`
- `_btn_cw_dtr_calibrate`
- `_cbq`
- `_cntCW_WPM`
- `_cntCWbandwidth`
- `_cntcwsbandwidth`
- `_cntr_nanoCW_WPM`
- `_dlgViewer`
- `_progStatus`
- `_progdefaults`
- `_push2talk`
- `_rigio`
- `_sldrCWxmtWPM`
- `_use_nanoIO`
- `_wf`
- `configuration::BaudRate(unsigned long)`
- `debug::level`
- `debug::log(debug::level_e, char const*, char const*, int, char const*, ...)`
- `debug::mask`
- `flrig_cwio_send_text(std::__1::basic_string<char, std::__1::char_traits<char>, std::__1::allocator<char>>)`
- `get_tx_char()`
- `nano_send_char(int)`
- `put_MODEstatus(char const*, ...)`
- `put_cwRcvWPM(double)`
- `put_echo_char(unsigned int, int)`
- `put_rx_char(unsigned int, int)`
- `set_CWwpm()`
- `set_FTkeyer()`
- `set_ICOMkeyer()`
- `set_KYkeyer()`
- `set_nanoCW()`
- `set_nanoWPM(int)`
- `set_nano_dash2dot(float)`
- `set_scope(double*, int, bool)`
- `set_scope_mode(Digiscope::scope_mode)`
- `set_scope_xaxis_1(double)`
- `viewaddchr(int, int, char, int)`
- `viewclearchannel(int)`
- `zmsec()`

Settings read (84 fields in `cw.cxx`, `view_cw.cxx`, `morse.cxx`): `progStatus.VIEWER_cwsquelch`, `progStatus.WK_online`, `progStatus.carrier`, `progStatus.show_channels`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.A_aelig`, `progdefaults.A_ring`, `progdefaults.A_umlaut`, `progdefaults.BaudRate`, `progdefaults.CATkeying_compensation`, `progdefaults.CW_KEYLINE`, `progdefaults.CW_KEYLINE_on_cat_port`, `progdefaults.CW_KEYLINE_on_ptt_port`, `progdefaults.CW_KEYLINE_serial_port_name`, `progdefaults.CW_apostrophe`, `progdefaults.CW_at_symbol`, `progdefaults.CW_backslash`, `progdefaults.CW_cal_speed`, `progdefaults.CW_close_paren`, `progdefaults.CW_colon`, `progdefaults.CW_dollar_sign`, `progdefaults.CW_exclamation`, `progdefaults.CW_fillen`, `progdefaults.CW_noise`, `progdefaults.CW_open_paren`, `progdefaults.CW_prosign_display`, `progdefaults.CW_prosigns`, `progdefaults.CW_quote`, `progdefaults.CW_semi_colon`, `progdefaults.CW_underscore`, `progdefaults.CW_use_paren`, `progdefaults.CWbandwidth`, `progdefaults.CWdash2dot`, `progdefaults.CWfarnsworth`, `progdefaults.CWkeycomp`, `progdefaults.CWlower`, `progdefaults.CWlowerlimit`, `progdefaults.CWmfilt`, `progdefaults.CWpost`, `progdefaults.CWpre`, `progdefaults.CWrange`, `progdefaults.CWrisetime`, `progdefaults.CWspeed`, `progdefaults.CWsweetspot`, `progdefaults.CWtrack`, `progdefaults.CWupper`, `progdefaults.CWupperlimit`, `progdefaults.CWuseSOMdecoding`, `progdefaults.CWusefarnsworth`, `progdefaults.CWusewordsworth`, `progdefaults.CWweight`, `progdefaults.CWwordsworth`, `progdefaults.C_cedilla`, `progdefaults.E_acute`, `progdefaults.E_grave`, `progdefaults.N_tilde`, `progdefaults.O_acute`, `progdefaults.O_slash`, `progdefaults.O_umlaut`, `progdefaults.PTT_KEYLINE`, `progdefaults.QSK`, `progdefaults.QSKamp`, `progdefaults.QSKfrequency`, `progdefaults.QSKrisetime`, `progdefaults.QSKshape`, `progdefaults.StartAtSweetSpot`, `progdefaults.U_circ`, `progdefaults.U_umlaut`, `progdefaults.VIEWERchannels`, `progdefaults.VIEWERtimeout`, `progdefaults.cwrx_attack`, `progdefaults.cwrx_decay`, `progdefaults.defCWspeed`, `progdefaults.enable_gpio_cw`, `progdefaults.gpio_cw_device`, `progdefaults.gpio_cw_line`, `progdefaults.pretone`, `progdefaults.rx_lowercase`, `progdefaults.use_ELCTkeying`, `progdefaults.use_FLRIGkeying`, `progdefaults.use_ICOMkeying`, `progdefaults.use_KNWDkeying`, `progdefaults.use_YAESUkeying`

## RSID

`rsid.cxx`, `rsid_defs.cxx` (included by it) and `rsid.h` are unmodified, in
`modems/rsid/`. The receive side is `cRsId::receive(float *, n)` on the same audio
the modem gets, at the modem's sample rate (fldigi's `trx.cxx`); it resamples to
11025 Hz itself. The transmit side is `cRsId::send(true)` right after the modem's
`tx_init()`, through the modem's `ModulateXmtr`.

When it hears an RSID, `cRsId::apply()` asks the program to act. These are the
engine's **rsid event** (`compat/shim.cxx` records them; `modem_decode -rsid` prints
`rsid: MODE at F Hz`); nothing switches modem here, that is the modem host's call:

- `notify_rsid(mode, freq)`, `notify_rsid_eot(mode, freq)`: fldigi's "RSID heard" dialog;
- `init_modem(mode, freq)`, `init_modem_squelch(mode, freq)`: switch to the mode at that
  frequency (with squelch held open, if `rsid_squelch`);
- `toggleRSID()`: with `rsid_auto_disable`, RSID receive turns itself off (kept: a setting);
- `note_qrg`, `rsid_eot_squelch`, `pskmail_notify_rsid`, `bcast_rsid_kiss_frame`,
  `data_io_enabled` (KISS/ARQ, none here), `set_rtty_tab_widgets`,
  `set_dominoex_tab_widgets` (display only): no-ops. `setup_mode()` also writes the RTTY,
  Olivia, Contestia and DominoEX settings of the mode it heard (and calls the
  Olivia/Contestia tab hooks, which set the FEC depth, see Olivia).

Stand-in `notify.h`: without it macOS's own `<notify.h>` (Darwin notifications) is
found. **Startup settings:** fldigi enables RSID for all modes in
`configuration::readDefaultsXML()`, not in the settings defaults
(`rsid_rx_modes.set()`, `rsid_tx_modes` without CW, BPSK31, RTTY, plus
`videoid_modes`, `cwid_modes`, `visible_modes`). The shim's
`fldigi_startup_defaults()` does the same; the engine's settings service must too.

Test (`tests/rsid_check.py`, ctest `rsid_loop`, `rsid_loop_0db`): no corpus clip
carries an RSID (the detector found none in all 156 clips at `clean` and `awgn0`), so
the clips are made with SimpleDigi's own transmit path (`modem_decode tx MODE F
out.wav TEST -rsid`) and listened to by the detector beside a BPSK31 modem. Over all
registered modes: 136 have an RSID code at default settings and all 136 are named
correctly, at the right frequency, clean, at 0 dB and at -10 dB S/N (3 kHz). No code:
MFSK4, QPSK500, OLIVIA-64/500, OLIVIA-64/1K, SCAMP (6), and RTTY at its default
settings (fldigi has codes only for 45/50/75 baud with particular shift and bits).
NAVTEX and SITOR-B transmit (fixed in S1b, see "Transmit text" below), but their RSID
is not heard by the detector (open: NAVTEX builds its whole message in one
`tx_process` call through its own transmit path).

Functions and globals it needs from the shim (symbols the object files leave undefined):

- `_active_modem`, `_cbq`, `_data_io_enabled`, `_mailclient`, `_mailserver`, `_progdefaults`, `_wf`
- `bcast_rsid_kiss_frame(int, int, int, int, int)`, `pskmail_notify_rsid(long)`
- `debug::log(...)`, `debug::level`, `debug::mask`
- `init_modem(long, int)`, `init_modem_squelch(long, int)`, `note_qrg(bool, char const*, char const*, long, unsigned long long, int)`
- `notify_rsid(long, int)`, `notify_rsid_eot(long, int)`, `rsid_eot_squelch()`, `toggleRSID()`
- `put_status(char const*, double, status_timeout)`
- `set_contestia_tab_widgets()`, `set_olivia_tab_widgets()`, `set_dominoex_tab_widgets()`, `set_rtty_tab_widgets()`

## SigID

TCIdigi's signal identifier (`SIGID-PLAN.md` in TCIdigi), unmodified, in `sigid/`:
the core (`sigid.cxx`, `segment.cxx`, `features.cxx`, `signatures.cxx`, `verify.cxx`,
headers) and `sigid_trx.cxx`, its hook into the receive loop. `verify.cxx` uses the
Jalocha MFSK core, so it gets the two fixes listed above. The program around it:
`sigid_start()` once, then `sigid_receive(float *, n, rate)` on every receive block
when `progdefaults.sigid` is on (`modem_decode -sigid`). Each newly identified
signal comes out through **`note_sigid(mode, label, audio_freq, confidence)`** (fldigi:
a clickable mark in the receive pane): the engine's **sigid event**. The waterfall
labels are read with `sigid_labels()` (polled by a UI, no hook).

`tools/sigid_scan.cxx` is TCIdigi's `sigid-scan` (unmodified): the core over WAV files,
JSON lines out. `tests/sigid/score_class.py` is TCIdigi's scorer (one import changed:
the bandwidth table now comes from `corpus_bands.py`, copied from `gen_corpus.py`,
which drives TCIdigi over TCI and is not needed). `tests/sigid/check_sigid.py`
compares exact / group / family counts with `tests/sigid/baseline.json` (ctest
`sigid_subset`, and `sigid_full` over the whole corpus, about 5 minutes).

Identification rate on the corpus (156 clips a set), the same as TCIdigi's Phase 6
figures (`SIGID-PLAN.md`) in every set:

| Set | exact | look-alike group | family |
|---|---|---|---|
| clean | 83 % | 96 % | 97 % |
| AWGN 10 dB | 84 % | 97 % | 99 % |
| AWGN 3 dB | 81 % | 94 % | 94 % |
| AWGN 3 dB, tilt | 79 % | 92 % | 92 % |
| AWGN 0 dB | 69 % | 77 % | 81 % |

Needs from the shim: `note_sigid(long, std::string, double, int)`, `debug::*`,
`_active_modem`, `_cbq`, `_progdefaults`. Settings read: `progdefaults.sigid`,
`sigid_ambiguous`, `sigid_marks`, `sigid_min_conf`, `sigid_repeat_s`,
`sigid_wf_labels` (and it writes `progdefaults.changed`). Since S4d SigID
reads them from the host's store (`sigid_use_settings()`), and
`sigid_enable()`, which wrote them, is gone (nothing called it).

## Olivia

**Since S4b (2026-12-03) Olivia uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), and `modern_alone` links it with `ModemBase`
and the DSP library alone. Its settings are `OliviaSettings`
(`modems/olivia/olivia_settings.h`); fldigi's mutex is gone (a host calls a
modem from one thread). The fixed modes no longer write their tones and
bandwidth into the settings, and the integration depth rule below is the
modem's own now (`olivia_fec_depth()`, read in place of `oliviasinteg` when
`olivia_reset_fec` is on); RSID, which still writes those settings when it
switches mode, applies the rule itself since S4d (`cRsId::reset_fec_depth`)
and calls the hook only for its count. The
receiver's tune margin is the setting's again at each new carrier (see
`docs/MODERNISING.md`, "Things Olivia taught"). The trailing silence below
still holds. The rest of this section is what Olivia needed before.

`olivia.cxx`, `olivia.h` and Pawel Jalocha's MFSK core (`jalocha/*.h`, also used by
Contestia) are unmodified. Two things to know:

- **A UI call with a settings side effect.** When a mode is chosen the modem
  writes the mode's tones and bandwidth into `progdefaults.oliviatones` /
  `oliviabw` and calls `set_olivia_tab_widgets()` to update the settings tab.
  fldigi's version of that function (in `fl_digi.cxx`) also sets
  `progdefaults.oliviasinteg`, the FEC integration depth the decoder uses,
  when `olivia_reset_fec` is on (off by default). The shim keeps that rule
  (`set_olivia_default_integ`): in the engine it belongs to the settings
  service, not the UI. Without it the decoder runs with whatever depth was
  saved last.
- **Prints after the audio ends.** The decoder holds a block or more; the
  registry gives every Olivia mode 10 s of trailing silence (`flush_s`).

New: `set_olivia_tab_widgets()`, `put_MODEstatus(const char *fmt, ...)` (the mode
label as text, e.g. the tones and bandwidth).
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `_cbq`
- `_progStatus`
- `_progdefaults`
- `_wf`
- `debug::level`
- `debug::log(debug::level_e, char const*, char const*, int, char const*, ...)`
- `debug::mask`
- `get_tx_char()`
- `put_MODEstatus(char const*, ...)`
- `put_Status1(char const*, double, status_timeout)`
- `put_Status2(char const*, double, status_timeout)`
- `put_echo_char(unsigned int, int)`
- `put_rx_char(unsigned int, int)`
- `set_olivia_tab_widgets()`
- `set_scope_mode(Digiscope::scope_mode)`

Settings read: `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.PSKsweetspot`, `progdefaults.StartAtSweetSpot`, `progdefaults.olivia8bit`, `progdefaults.olivia_start_tones`, `progdefaults.oliviabw`, `progdefaults.oliviasinteg`, `progdefaults.oliviasmargin`, `progdefaults.oliviatones`; written: `oliviatones`, `oliviabw` (and `oliviasinteg` through the hook).

## Contestia

**Since S4b (2026-12-03) Contestia uses none of these**, as Olivia (above):
`ContestiaSettings` (`modems/contestia/contestia_settings.h`, with
`rx_lowercase`), the depth rule and the tune margin the same.

`contestia.cxx`, `contestia.h` unmodified; Olivia's sibling (same Jalocha core,
6-bit upper-case alphabet; the test compares without regard to case). Same
settings side effect through `set_contestia_tab_widgets()` (`contestiasinteg`,
when `contestia_reset_fec` is on), and the same 10 s trailing silence.
Needs from the shim: the same list as Olivia, with `set_contestia_tab_widgets()`
in place of `set_olivia_tab_widgets()`.

Settings read: `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.PSKsweetspot`, `progdefaults.StartAtSweetSpot`, `progdefaults.contestia8bit`, `progdefaults.contestia_start_tones`, `progdefaults.contestiabw`, `progdefaults.contestiasinteg`, `progdefaults.contestiasmargin`, `progdefaults.contestiatones`, `progdefaults.rx_lowercase`

## Hell (Feld Hell, Slow Hell, Hell X5/X9, FSK Hell 245/105, Hell 80)

`feld.cxx`, `feld.h`, `feldfonts.cxx` and the 15 font files are copied; one change
in `feld.cxx` (see the changes table): each received column is reported once.
`mbuffer.h` is copied with them. The display (fldigi's `Raster` widget, `FHdisp`)
is not.

Modernised in S4b (2026-12-03): the modem reaches the world through its
context only (`docs/MODERNISING.md`); settings in `modems/feld/feld_settings.h`.
A received column leaves through the modem's event sink, as a row of an
open-ended grey picture: `image_start_kind(IMAGE_HELL, width = column pixels,
height 0)` at the first column, then `image_row_grey(row, width, pixels)` for
every column, first-received pixel first, dark = signal. A new picture starts
when the column height changes or when the sink has ended the one that was
open (`image_active()`); the state is the modem's own (it was one static in
the shim for every Hell modem). Height 0 means the rows keep coming while the
modem runs; a display draws each row as a vertical column, bottom up, and
stacks it on the one before (as fldigi does) so a character cut by the column
phase is still seen whole. `HellRcvWidth` (draw each column 1 to 4 times) and
`HellMarquee` are the display's and are not read; `HellBlackboard` is still
read by the modem (it inverts the pixels it sends). The transmitter also feeds
its own audio to its receiver, as fldigi's did, so a transmission shows in the
raster as it is sent.

Under the shim (`modem_decode`) the bridge hands the Hell picture events to
`compat/shim_c.cxx` (`hell_image_start`, `hell_image_row`, ...), which keeps
the columns for `-ocr` and `-image` (or passes them to a hook sink); the hook
count `put_rx_data` counts the columns there. The hooks `put_rx_data`,
`FHdisp`, `sldrHellBW` and the stand-in `FL/Fl_Value_Slider.H` are gone.

Testing: Hell has no text. `modem_decode -ocr` reads the received columns back
as text with the font the modem sends (`tools/hell_ocr.cxx`: columns back in
time order, sampled at the 14 symbols a column, the font fitted by dynamic
programming at every column phase), so `tests/check.py` scores Hell like the
text modes, case-blind. `-image F` writes the raster as fldigi shows it.
TCIdigi's baseline has no Hell text (0 characters for every Hell clip).
Inherited from fldigi until S4i: the X5, X9 and Hell 80 raster was blurred
or mostly noise (X5 38 to 47%, X9 19 to 23%, Hell 80 18% at 10 dB and below).
The cause was the receive filter: `restart()` makes it for the mode's own
width, and the first block after it replaced that with the one working width
`HELL_BW` (fldigi's filter slider, 245 Hz by default) at half the cutoff, for
every mode; fldigi did the same (its slider set `HELL_BW`, nothing set it per
mode, and its per-mode widths `HELL_BW_FH` ... were written, never read).
Since S4i `HELL_BW` 0, the default, takes fldigi's default width for the mode
(`feld::mode_filter_width`: 245, 30, 1225, 2205, 250, 120, 450 Hz), still at
half the cutoff; X5, X9 and Hell 80 read 97 to 99% from clean down to 3 dB.
Another `HELL_BW` is used for every mode, as before. The FSK modes
(FSKH245, FSKH105, Hell 80) measure phase, not amplitude: with nothing in
their own band, a strong signal 1 kHz away steers them, and their raster goes
dark with its pattern (seen on the air in S4b).

Settings read (S4b): `HELL_BW`, `HellRcvHeight`, `HellBlackboard`,
`HellXmtWidth`, `HellXmtIdle`, `HellPulseFast`, `hellagc`, `feldfontnbr`; the
receive controls squelch and squelch level. No longer read: `HELL_BW_FH`,
`_SH`, `_X5`, `_X9`, `_FSKH245`, `_FSKH105`, `_HELL80` (fldigi wrote them,
nothing read them), `HellMarquee`, `HellRcvWidth`, `StartAtSweetSpot`,
`PSKsweetspot`, the saved carrier.

## FSQ

Modernised in S4b (2026-12-03, `docs/MODERNISING.md`): FSQ calls no hook.
`fsq.cxx` (changed, see the changes table), `fsq.h`, `fsq_varicode.cxx`
(its tables `const` since S4b), `crc8.h` are copied. New files:
`fsq-pic.cxx` (headless, replaces fldigi's FLTK picture windows: a received
picture goes to the modem's `RxPicture` and ends with `image_end`; a picture
handed to `send_picture` is staged at 160x120 colour or 120x150 grey and
sent with the header `allcall% S` or `allcall% m`), `fsq_settings.h` (every
setting read) and `heard_list.h` (`simpledigi::HeardList`, the heard list
fldigi kept in a list widget for the program; each FSQ modem has its own).
`fsq_monitor.cxx` (the monitor window) and `bitmaps.cxx` are not brought in.
Until S4b the heard list was `fsq_station.cxx`; it went to IFKP
(`modems/ifkp/ifkp_station.cxx`) until IFKP's S4b, and both modems now own a
`HeardList` (`modems/base/heard_list.h`; FSQ's S4b had it in `modems/fsq`).

FSQ is a station protocol: `name:crc text` frames, directed to a call,
`allcall` or `cqcqcq`, with a trigger character after the call (`?` asks for
S/N, `$` the heard list, `@` the QTH, `&` the QTC text, `^` the program
version, `#` save a message, `+` send a file back, `%` a picture follows,
`|` an alert, `!`/`~` repeat, `;` relay, `>`/`<` faster/slower, `*` wake).
That parsing (`parse_rx_text` and the `parse_*` functions) stays in the modem
unchanged. What it wants done leaves as `message` events on the modem's
event sink (`EventSink::message(kind, text, fields, n)`):

| kind | text | fields | fldigi did |
|---|---|---|---|
| `fsq.rx` | the line for the FSQ pane | `style`: `directed`, `alert`, ... | wrote it to the FSQ receive pane |
| `heard` | | `mode`, `call`, `time` (UTC HH:MM), `snr` | added it to the heard list widget |
| `heardAged`, `heardClear` | | `mode`, `call` | removed list entries |
| `fsq.reply` | what the protocol answers | `to`, `delayS` | queued it and transmitted when the squelch closed |
| `fsq.alert` | the `|` message | | a notifier window |
| `fsq.file` | the `#` message | `from`, `name`, `append` | wrote it to a file in its temp folder |
| `fsq.fileRequest` | the request | `from`, `name`, `relay` | read that file and transmitted it |
| `fsq.imageSend` | the picture header | | |

The modem never transmits on its own: a host that wants fldigi's automatic
answers sends `fsq.reply` text through its transmit path, after `delayS`
seconds and once the channel is quiet, subject to its transmit lock. The
sounder (a transmission every 1 to 60 minutes, setting `fsq_sounder`) is the
host's too; the modem no longer reads the setting. The FSQ receive
characters are the receive text (`put_rx_char`); the monitor pane's markers
(`<bot>`, time, `<eol>`, `<eot>`) are receive text with the `CTRL` style,
and the settings dump the modem prints on start has the `ALTR` style. The
bridge (`compat/bridge.cxx`) keeps that styled text from the plain decode of
`modem_decode`: `ALTR` text always, `CTRL` text while the main modem is FSQ
(CW's prosigns are `CTRL` text and stay in the decode); `-v` prints it as
`fsq monitor (alert|control): line`, one line at a time
(`rx_styled_char`, `compat/shim_c.cxx`). SELCAL ("ACTIVE"/"ASLEEP": answer
directed messages or only the `*` wake-up) is a member of the modem, active,
and nothing puts it to sleep. Times (the heard list, `#` messages, alerts)
come from the audio clock when the host has one, else the computer's. FSQ
transmits at 1500 Hz whatever the carrier, as in fldigi
(`get_txfreq_woffset`); the host's CW ID and video ID go there too.

Hooks it had until S4b: `display_fsq_rx_text`, `display_fsq_mon_text`,
`write_fsq_que`, `fsq_que_clear` (the queue status line: the events say it),
`btn_SELCAL`, `enableSELCAL`, `zshowtime`, `TempDir` (for the two log files,
gone), `proto_message` (the `message` hook, which only the bridge calls now). `zdate` and
`ztime` stayed for IFKP until its S4b. `fl_filename_name` is a local function of `fsq.cxx`.

Testing: the corpus FSQ clip holds only the frame header (`KC2RGW:`): fldigi's
generator put the text in the main transmit pane, which FSQ does not read.
It decodes as TCIdigi's audit log shows it. `tests/proto_check.py` (ctest
`proto_fsq`) sends and receives plain text, a directed `?` query (heard, a
reply request with the S/N, the directed line), a directed message, and a
160x120 colour picture. `modem_decode -set NAME=VALUE` sets any setting
(here `myCall`, `fsq_directed`, `fsq_lowercase`), and modem_decode prints
each protocol message as `message KIND: text [key=value]`. `modern_alone`
runs two FSQ stations and two decoders, each with its own heard list;
`engine_decoders` two FSQ decoders in one engine.

Inherited, not changed: a received picture starts late by a fixed amount
(about 885 samples at 12 kHz in the test, 1.8 lines of 160); fldigi corrects
it by hand with its phase and slant controls, which are left out. The
receiver does not depend on `fsqbaud` (it finds the symbol length itself);
the setting is the transmit speed.

Settings read (`modems/fsq/fsq_settings.h`): `fsqbaud`, `fsqhits`,
`fsq_movavg`, `fsq_directed`, `fsq_lowercase`, `fsq_heard_aging`,
`add_fsq_msg_dt`, `always_append`, `fsqQTCtext`, `myCall`, `myQth`; the
receive controls squelch and squelch level. No longer read: `fsq_sounder`,
`fsq_notify_time_out`, `fsq_enable_heard_log`, `fsq_heard_log`,
`fsq_enable_audit_log`, `fsq_audit_log`; `fsq_rx_abort` (the picture
window's abort button) is a member never set.

## IFKP

Modernised in S4b (2026-12-03, `docs/MODERNISING.md`): IFKP calls no hook.
`ifkp.cxx` (changed, see the changes table), `ifkp.h`, `ifkp_varicode.cxx`
(its tables `const` since S4b; `ifkp_ascii`, the audit log's character names,
gone with the log) and `tux.cxx` (the default avatar, a 59x74 picture of
Tux, `const`) are copied. New files: `ifkp-pic.cxx` (headless, replaces
fldigi's FLTK picture windows: received pictures and avatars go to the
modem's two `RxPicture`s, which end each with `image_end`; a picture handed
to `send_picture` is sent as the station's avatar when it is 59x74 (`pic%A`),
any other is scaled to 160x120 and sent colour or grey (`pic%S`, `pic%s`);
`send_avatar(rgb)` sends an avatar, Tux when given none) and `ifkp_settings.h`
(every setting read). The heard list is the modem's own `HeardList`
(`modems/base/heard_list.h`, shared with FSQ).

IFKP's text is ordinary receive text (`put_rx_char`). Its protocol is lighter
than FSQ's: "de CALL" in the text puts CALL on the modem's heard list (a
`heard` event with `mode` IFKP; time from the audio clock when the host has
one), and `pic%X` in the text announces a picture (`X` gives size and colour;
`A` is an avatar). Neither needs the host to do anything. The call search
(the last 20 characters, a `std::regex` for the call, as FSQ) is the
modem's: fldigi kept its characters in a file static, one buffer for every
IFKP in the program.

Hooks it had until S4b: `activate_ifkp_image_item` (the "send picture" menu
item), `btnOffsetOn` and `ctrl_freq_offset` (fldigi's test-signal window
offset; never on here), `zdate`, `ztime` and `TempDir` (the two log files),
`AvatarDir` (the avatar file), `start_tx` (a picture started a transmission),
`proto_message` through `ifkp_station.cxx`. fldigi's `modem` class lost its
three IFKP members and `ifkp_modem`.

Testing: the corpus IFKP clip is the idle tone only (fldigi's generator put the
text in the main transmit pane, which IFKP does not read); one character
decodes, as in TCIdigi's baseline. `tests/proto_check.py` (ctest `proto_ifkp`)
sends and receives text with "de K1ABC" (text and heard event), a 160x120
colour picture and a 59x74 avatar. Both pictures land in place.
`modern_alone` runs two IFKP stations at once (text, then a colour and a
grey picture, then an avatar) and two decoders, each with its own call
search, heard list and pictures; `engine_decoders` two IFKP decoders.

Inherited, not changed: the first character of a transmission's text is
dropped when a picture goes first (`tx_process` reads it and sends the
picture); with the frequency lock on (`ifkp_freqlock`, the default) IFKP
receives and transmits at 1500 Hz whatever the carrier; the receive moving
average is 3 blocks after `init()` whatever the speed (`restart()` sets 4,
or 3 at 2x); a received picture starts a fixed amount late (no phase and
slant controls here).

Settings read (`modems/ifkp/ifkp_settings.h`): `ifkp_baud`, `ifkp_freqlock`;
the receive controls squelch and squelch level. No longer read: `myCall` and
`ifkp_lowercase` (copied into a member nothing read), `ifkp_enable_heard_log`,
`ifkp_heard_log`, `ifkp_enable_audit_log`, `ifkp_audit_log`,
`ifkp_avatar_image_file`, `operCall`, `PSKsweetspot`, `StartAtSweetSpot`;
`ifkp_rx_abort` (the picture window's abort button) is a member never set.

## WEFAX (IOC 576, IOC 288)

Modernised in S4b (2026-12-03, `docs/MODERNISING.md`): WEFAX calls no hook.
`wefax.cxx` (changed, see the changes table) and `wefax.h` are copied.
fldigi's `wefax-pic.cxx` (1,455 lines, the 17 FLTK includes: receive and send
windows) and `wefax_map.cxx` (the picture widget, PNG writing with
zlib/libpng) are not; `wefax.cxx` reached them only through the static class
`wefax_pic`, whose calls are now members of the modem in a new headless
`wefax-pic.cxx`. New file: `wefax_settings.h` (every setting read). The
split took hours, not days: the DSP never touched a widget.

Receive: each fax line leaves as a grey image row,
`image_start_kind(IMAGE_FAX, width, 0)` then `image_row_grey(line, width,
pixels)`; width is the fax width (1809 pixels at IOC 576, 904 at IOC 288),
height 0 because a fax's length is known only at its end. The APT stop ends
the picture (`image_end`) and is a `wefax.image` message (text: fldigi's PNG
comment block, LPM, carrier, correlation figures; fields `name`, the file name
fldigi would have saved it under, and `rows`). `wefax.log` carries the log
record fldigi would have written (`WEFAX_AdifLog`, default off; fields
`call`, `mode`, `freqHz`). Left out, all display work: horizontal centring,
slant correction, noise removal, binary threshold, PNG files.

Send: `send_picture(rgb, w, h, grey)` after `tx_init()` (`modem_decode tx
WEFAX576 F out.wav -image pic.ppm`) takes the picture in memory and sends it in
grey at 120 lines a minute, stretched to the fax width. A transmission with no
picture ends at once and sends nothing.

Inherited, not changed: `rx_init()` and `tx_init()` move the modem to
`WEFAX_Center` (1900 Hz) whatever carrier the host set, so every WEFAX
decoder receives at the centre; AFC searches around the carrier the host set
(`Spectrum::peak()`). The APT start tones (300 Hz at IOC 576, 675 Hz at IOC
288) and the stop tone (450 Hz) are fixed audio frequencies found through the
spectrum's power, not offsets from the carrier: two faxes on different
carriers still hear each other's APT tones, and a stop tone ends every fax
being received. Without a spectrum from the host there is no APT detection,
so no fax starts or ends on its tones.

`wefax::rx_process` ignores any block longer than 512 samples, as fldigi's
receive loop never gives one; `modem_decode` feeds every modem at most 512
samples a call (it gave the resampled 11025 Hz modems about 705; DominoEX
scores are unchanged). The engine host must keep the same rule.

Hooks it had until S4b: `activate_wefax_image_item`, `wefax_fax_row_store`
(modem_decode's growing picture; now `fax_image_row`, which the bridge
calls), `cQsoRec` (stand-in in `logbook.h`), `start_tx` and
`qrunner::flush` (fldigi's XML-RPC transmit), `put_MODEstatus`,
`set_scope_mode`, `progStatus.afconoff` (now `rx().afc`), the
`wf->powerDensity`/`powerDensityMaximum` waterfall (now the `Spectrum`), and
the widget stand-ins of `wefax-pic.h`.

Testing: the corpus has no WEFAX. `tests/proto_check.py wefax_picture`
(ctest `wefax_loop`) sends a 400x120 card as a grey IOC 576 fax and checks
the received 1809-pixel lines against it (mean difference 7.4 per pixel; the
picture starts 5 lines in, after phasing) and that the APT stop ended it.
`modern_alone` sends an IOC 576 fax at 1100 Hz and an IOC 288 fax at 2600 Hz
(shift 850) side by side, mixes them with the second starting at the first's
stop tone, and has two decoders with AFC on, sharing one spectrum, each end
its own fax (mean difference 10.0 and 5.8); it also checks that an aborted
transmission stops. `engine_decoders` runs a WEFAX576 and a WEFAX288 decoder
on one mix and compares each with `modem_decode`, picture by picture.

Settings read (`modems/wefax/wefax_settings.h`): `WEFAX_Center`,
`WEFAX_Shift`, `wefax_filter`, `wefax_correlation`, `wefax_correlation_rows`,
`WEFAX_MaxRows`, `WEFAX_AdifLog`, `wefax_lpm_288`, `wefax_lpm_576`; the
receive control AFC.

## Packet (pkt.cxx): not brought in

`src/packet/pkt.cxx` is not built by TCIdigi (it is commented out in `Makefile.am`,
and `MODE_PACKET` is commented out in `globals.h`). It cannot be built without
changing its source or the shared headers: the `configuration` struct has none of
the `PKT_*` settings it reads (`PKT_BAUD_SELECT`, `PKT_PreferXhairScope`,
`PKT_LOSIG_RXGAIN`, `PKT_LOSIG_TXGAIN`, `PKT_HISIG_RXGAIN`, `PKT_HISIG_TXGAIN`), there is no
mode number for it, and `pkt.h` uses `MAX_ZLEN` and `string` without declaring
them and `FLDIGI_VERSION_*` that only fldigi's build defines. It has no recording in the
corpus. Left out; revisit if a packet mode is wanted (it would be new work, not a port).

## PSK (with the base class `modems/base`, `mfsk` varicode/interleaver and `cw` Morse table it uses)

**Since S4a (2026-12-02) PSK uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`): its object files leave no symbol of the
shim undefined, and the test `modern_alone` keeps it so. The list below is
what it needed before, kept because it is the baseline the other modems'
counts start from, and because the base class `modem` still needs its part
of it for them.

Baseline set, all hooks counted from here. The shim also provides the global
`rtty::BAUD`/`rtty::BITS` tables the modem base class reads (now from rtty.cxx).
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `put_status(char const*, double, status_timeout)`
- `viewaddchr(int, int, char, int)`
- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_Status2(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_echo_char(unsigned int, int)`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `viewclearchannel(int)`
- `psk_browser_keeps_text()`
- `set_phase(double, double, bool)`
- `waterfall::powerDensity(double, double)`
- `_active_modem`
- `_bHistory`
- `_cbq`
- `_mailclient`
- `_mailserver`
- `_progStatus`
- `_progdefaults`
- `_wf`
- `_PERFORM_CPS_TEST`
- `_TXscard`
- `put_Bandwidth(int)`
- `pskmail_notify_s2n(double, double, double)`
- `callback_set_metric(double)`
- `trx_xmit_wfall_queue(int, double const*, unsigned long)`
- `center_rxfilt_at_track()`
- `put_freq(double)`
- `debug::log(debug::level_e, char const*, char const*, int, char const*, ...)`
- `debug::mask`
- `debug::level`
- `_mode_info`
- `_trx_state`

Settings read: `progStatus.VIEWER_psksquelch`, `progStatus.afconoff`, `progStatus.carrier`, `progStatus.psk8DCDShortFlag`, `progStatus.show_channels`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.ACQsn`, `progdefaults.HighFreqCutoff`, `progdefaults.LowFreqCutoff`, `progdefaults.PSKmailSweetSpot`, `progdefaults.PSKsweetspot`, `progdefaults.Pskmails2nreport`, `progdefaults.SearchRange`, `progdefaults.ServerACQsn`, `progdefaults.ServerAFCrange`, `progdefaults.ServerCarrier`, `progdefaults.ServerOffset`, `progdefaults.StartAtSweetSpot`, `progdefaults.StatusDim`, `progdefaults.StatusTimeout`, `progdefaults.VIEWERchannels`, `progdefaults.VIEWERtimeout`, `progdefaults.pilot_power`, `progdefaults.pskpilot`, `progdefaults.report_when_visible`, `progdefaults.softPSK`, `progStatus.EnableVideo_ID`, `progStatus.kpsql_enabled`, `progStatus.tx_lock`, `progStatus.txlevel`, `progdefaults.CWIDwpm`, `progdefaults.CWid`, `progdefaults.DOMINOEX_FEC`, `progdefaults.HighFreqCutoff`, `progdefaults.ID_SMALL`, `progdefaults.LowFreqCutoff`, `progdefaults.PSKmailSweetSpot`, `progdefaults.PSKsweetspot`, `progdefaults.PTTrightchannel`, `progdefaults.QSKfrequency`, `progdefaults.RxFilt_track_wf`, `progdefaults.SoftStart`, `progdefaults.TxOffset`, `progdefaults.contestiabw`, `progdefaults.contestiatones`, `progdefaults.cwid_modes`, `progdefaults.macroCWid`, `progdefaults.macroid`, `progdefaults.macrotextid`, `progdefaults.myCall`, `progdefaults.noise`, `progdefaults.oliviabw`, `progdefaults.oliviatones`, `progdefaults.pretone`, `progdefaults.rtty_baud`, `progdefaults.rtty_bits`, `progdefaults.sendid`, `progdefaults.sendtextid`, `progdefaults.strTextid`, `progdefaults.videoid_modes`, `progdefaults.videowidth`, `progdefaults.vidlimit`, `progdefaults.vidmodelimit`, `progdefaults.viewXmtSignal`, `progdefaults.A_aelig`, `progdefaults.A_ring`, `progdefaults.A_umlaut`, `progdefaults.CW_apostrophe`, `progdefaults.CW_at_symbol`, `progdefaults.CW_backslash`, `progdefaults.CW_close_paren`, `progdefaults.CW_colon`, `progdefaults.CW_dollar_sign`, `progdefaults.CW_exclamation`, `progdefaults.CW_open_paren`, `progdefaults.CW_prosign_display`, `progdefaults.CW_prosigns`, `progdefaults.CW_quote`, `progdefaults.CW_semi_colon`, `progdefaults.CW_underscore`, `progdefaults.C_cedilla`, `progdefaults.E_acute`, `progdefaults.E_grave`, `progdefaults.N_tilde`, `progdefaults.O_acute`, `progdefaults.O_slash`, `progdefaults.O_umlaut`, `progdefaults.U_circ`, `progdefaults.U_umlaut`

## MT63

**Since S4b (2026-12-02) MT63 uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), like PSK, RTTY, SCAMP, Throb and DominoEX,
and `modern_alone` links it with `ModemBase` and the DSP library alone. Its
settings are `Mt63Settings` (`modems/mt63/mt63_settings.h`); `Fl::awake()`
and fldigi's mutex are gone (a host calls a modem from one thread); the
saved carrier and the waterfall's, which it read only to choose where to
start, are the host's choice now (`mt63_at500` and `mt63_centered` still hold
it at a fixed place). The trailing silence below still holds: the engine
feeds every decoder the longest `flush_s` of the decoders running. The rest
of this section is what MT63 needed before.

No new function or global. One stub-header addition: `Fl::awake()` (a static FLTK
call, in `compat/include/fltk_stub.h`), made twice in the transmit tone
preamble. Reads the `mt63_*` settings. The decoder wants the long-interleave
modes fed some seconds of silence after the audio ends (`modem_decode -tail`,
default 8 s for MT63): the engine must keep running the receive loop for a few
seconds after the audio stops.
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_Status2(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_echo_char(unsigned int, int)`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `_progStatus`
- `_progdefaults`
- `_wf`

Settings read: `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.mt63_8bit`, `progdefaults.mt63_at500`, `progdefaults.mt63_centered`, `progdefaults.mt63_rx_integration`, `progdefaults.mt63_tone_duration`, `progdefaults.mt63_twotones`, `progdefaults.mt63_usetones`

## DominoEX

**Since S4b (2026-12-02) DominoEX uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), like PSK, RTTY, SCAMP and Throb, and
`modern_alone` links it with `ModemBase` and the DSP library alone. Its
settings are `DominoexSettings` (`modems/dominoex/dominoex_settings.h`);
secondary text goes to the event sink's secondary channel; the sweet spot
settings and the saved carrier, which it read only to choose where to start,
are the host's choice now. `tcidigi_version.h` is still included: it only
defines the program name for the default secondary text. The 11025 Hz rule
below holds for every decoder: the engine resamples per decoder. The rest of
this section is what DominoEX needed before.

New: `put_sec_char` (secondary-channel text, shown in a separate pane),
`set_scope`, `set_video` (scope traces, which the engine can drop or forward).
New stub header: `tcidigi_version.h` (program name and version, put into the
secondary text). **The modem runs at 11025 Hz for DOMEX5/11/22/44/88: the engine must convert
the input to `modem->get_samplerate()` before `rx_process`** (modem_decode does
it with libsamplerate; `progdefaults.sample_converter` picks the quality).
The 8 kHz-only first version of the test decoded those five modes as garbage.
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_sec_char(char)`
- `put_echo_char(unsigned int, int)`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `set_scope(double*, int, bool)`
- `set_video(double*, int, bool)`
- `_progStatus`
- `_progdefaults`
- `_wf`

Settings read: `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.DOMINOEX_BW`, `progdefaults.DOMINOEX_FEC`, `progdefaults.DOMINOEX_FILTER`, `progdefaults.DomCWI`, `progdefaults.PSKsweetspot`, `progdefaults.SoftStart`, `progdefaults.StartAtSweetSpot`, `progdefaults.secText`, `progdefaults.slowcpu`, `progdefaults.softDOMINOEX`

## Throb

**Since S4b (2026-12-02) Throb uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), like PSK, RTTY and SCAMP, and `modern_alone`
links it with `ModemBase` and the DSP library alone. It reads one setting
of its own, `rx_lowercase`; the sweet spot settings and the saved carrier,
which it read only to choose where to start, are the host's choice now. The
idle NUL still holds: the engine's event sink and `modem_decode` drop it.
The rest of this section is what Throb needed before.

No new function or global. Behaviour to keep: Throb calls `put_rx_char(0)` for
idle symbols; the receiving side must ignore a NUL, not store it.
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_echo_char(unsigned int, int)`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `set_scope(double*, int, bool)`
- `_progStatus`
- `_progdefaults`
- `_wf`

Settings read: `progStatus.afconoff`, `progStatus.carrier`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.PSKsweetspot`, `progdefaults.StartAtSweetSpot`, `progdefaults.rx_lowercase`

## NAVTEX and SITOR-B

**Since S4b (2026-12-02) NAVTEX uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), like PSK, RTTY, SCAMP, Throb, DominoEX and
MT63, and `modern_alone` links it with `ModemBase` and the DSP library
alone. Its settings are `NavtexSettings` (`modems/navtex/navtex_settings.h`:
`ITA2`, `NVTX_MinSizLoggedMsg`). The logging to the logbook and a KML file,
with the station list behind it, is gone (all three were stand-ins that
dropped what they got), and with it `QsoHelper`, `record_loader.h`,
`kmlserver.h` and `coordinate`; so are `start_tx` (fldigi's XML-RPC
`send_message`), the queue of received messages for XML-RPC, and the filter
mutex. AFC's peak search is `Spectrum::peak()` around the carrier the host
set. The "Transmit text" rule below still holds, and NAVTEX now also stops
at the ETX. The rest of this section is what NAVTEX needed before.

New functions/globals: `start_tx` (the modem's transmit queue asks the UI to
switch to transmit), `QsoHelper` (a logbook record: constructor, `Push`, destructor),
`waterfall::powerDensityMaximum` (AFC peak search; ported from `WFdisp`, in the
shim). New waterfall members used: `rfcarrier()` (the RF dial frequency in Hz,
from the rig; 0 here). Stand-in headers: `record_loader.h` (station list
download, here it loads nothing so the station lookup is skipped), `kmlserver.h`
(KML placemarks for Google Earth, `Broadcast` does nothing), `logbook.h`,
`FL/fl_ask.H` (`fl_alert`), plus the real `field_def.h`. The real helper code it needs
was copied unmodified: `coordinate`, `locator`, `strutil`, `re` and fldigi's
bundled `compat/regex.c` (compiled as C, with `-include stdint.h`). Without a
station list, `NVTX_AdifLog` and `NVTX_KmlLog` (both off by default) would do nothing useful.
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `put_status(char const*, double, status_timeout)`
- `get_tx_char()`
- `put_Status2(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_echo_char(unsigned int, int)`
- `put_MODEstatus(long)`
- `start_tx()`
- `debug::log(debug::level_e, char const*, char const*, int, char const*, ...)`
- `debug::mask`
- `debug::level`
- `QsoHelper::Push(ADIF_FIELD_POS, std::basic_string<char, std::char_traits<char>, std::allocator<char>> const&)`
- `QsoHelper::QsoHelper(int)`
- `QsoHelper::~QsoHelper()`
- `waterfall::powerDensity(double, double)`
- `waterfall::powerDensityMaximum(int, int const (*) [2]) const`
- `_mode_info`
- `_progStatus`
- `_progdefaults`
- `_trx_state`
- `_wf`

Settings read: `progStatus.afconoff`, `progdefaults.ITA2`, `progdefaults.NVTX_AdifLog`, `progdefaults.NVTX_KmlLog`, `progdefaults.NVTX_MinSizLoggedMsg`, `progdefaults.myLocator`

## SCAMP

**Since S4b (2026-12-02) SCAMP uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), like PSK and RTTY, and `modern_alone` links
it with `ModemBase` and the DSP library alone. Its viewer, `view_scamp`
(a copy of RTTY's signal browser), is gone: fldigi's SCAMP never made one
(the pointer was always null), and it was the only reason SCAMP read RTTY's
settings and needed RTTY built. So were the unused `scamp_now()` and
`scamp_sleep()` (a busy-wait over `nano_sleep`). It reads two settings of
its own, `ScampResync` and `ScampRepeat`. The rest of this section is what
SCAMP needed before.

No new function or global, but three dependencies worth knowing:
(1) `view_scamp.cxx` (SCAMP's multi-channel viewer, like `viewpsk` for PSK) uses
`rtty::numshifts`, so **SCAMP links only with the RTTY modem built**; (2)
`waterfall::redraw_marker()` (repaint the carrier marker; a no-op here), (3) `Viewer.h`
must bring in `viewpsk.h` for `NULLFREQ` and declare `dlgViewer`, as the real header
does (the stand-in `confdialog.h` includes `Viewer.h` for the same reason). Uses
the RTTY settings (`rtty_*`, `RTTY_BW`, ...) for its viewer. (It included `synop.h`
for nothing; that include went with SYNOP in S4b, and `scamp.cxx` now includes
`<sys/time.h>` itself, which it had through RTTY's `fsk.h`.)
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `viewaddchr(int, int, char, int)`
- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_Status2(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `put_echo_char(unsigned int, int)`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `viewclearchannel(int)`
- `waterfall::powerDensity(double, double)`
- `_bHistory`
- `_cbq`
- `_progStatus`
- `_progdefaults`
- `_wf`

Settings read: `progStatus.VIEWER_rttysquelch`, `progStatus.carrier`, `progStatus.show_channels`, `progdefaults.LowFreqCutoff`, `progdefaults.RTTY_BW`, `progdefaults.ScampRepeat`, `progdefaults.ScampResync`, `progdefaults.UOSrx`, `progdefaults.VIEWERchannels`, `progdefaults.VIEWERtimeout`, `progdefaults.report_when_visible`, `progdefaults.rtty_afcspeed`, `progdefaults.rtty_baud`, `progdefaults.rtty_bits`, `progdefaults.rtty_custom_shift`, `progdefaults.rtty_parity`, `progdefaults.rtty_shift`, `progdefaults.rtty_stop`

## RTTY (with SYNOP)

**Since S4b (2026-12-02) RTTY uses none of these.** It is a modernised
modem (`docs/MODERNISING.md`), like PSK, and `modern_alone` links it with
`ModemBase` and the DSP library alone. Two things went with the change:
the keying of a rig's FSK input (FLRIG, nanoIO, Navigator, WinKeyer, a
serial port's DTR or RTS: `fsk.cxx` is gone, and so are the shim's stubs
that only RTTY called) and SYNOP (`compat/fldigi/synop.cxx` and
`synop.h` are gone, with `PKGDATADIR`). Both were dead here: the engine
has no keying outputs, and SYNOP's only outputs were a log record and a
KML file, which are stand-ins. The list below is what RTTY needed before.

New: the rig FSK keying outputs, all transmit side, all no-ops here:
`flrig_fskio_send_text`, `flrig_get_idles/stopbits/baud` (FLRIG), `nano_send_char`
(nanoIO), `Nav_send_char` and `use_Nav` (Navigator), `WKFSK_send_char` (WinKeyer),
`start_deadman`/`stop_deadman` (transmit watchdog), and the serial-port class `Cserial`
with the global `rigio` (DTR/RTS keying; fldigi's `serial.cxx` is not built: the
shim has a dummy `Cserial` whose `OpenPort` fails). Also `MilliSleep` (pacing; no sleep
here), `set_zdata` (phase-scope trace), `bHighSpeed` (a flag of the receive loop). SYNOP
(weather telegram decoder fed by RTTY text; `compat/fldigi/synop.cxx`, copied unmodified)
uses the same KML and logbook stand-ins as NAVTEX; its output is off by default
(`SynopAdifDecoding`, `SynopKmlDecoding`) and `PKGDATADIR` (its data directory) is set to "data".
The `rtty::BAUD`, `BITS` and `numshifts` definitions that the shim gave to the base class
and SCAMP are gone: `rtty.cxx` defines them.
Functions and globals it needs from the shim (symbols the object files leave undefined):

- `_MilliSleep`
- `viewaddchr(int, int, char, int)`
- `get_tx_char()`
- `put_Status1(char const*, double, status_timeout)`
- `put_Status2(char const*, double, status_timeout)`
- `put_rx_char(unsigned int, int)`
- `stop_deadman()`
- `Nav_send_char(int)`
- `put_echo_char(unsigned int, int)`
- `start_deadman()`
- `flrig_get_baud()`
- `nano_send_char(int)`
- `put_MODEstatus(long)`
- `set_scope_mode(Digiscope::scope_mode)`
- `WKFSK_send_char(int)`
- `flrig_get_idles()`
- `viewclearchannel(int)`
- `flrig_get_stopbits()`
- `flrig_fskio_send_text(std::basic_string<char, std::char_traits<char>, std::allocator<char>>)`
- `psk_browser_keeps_text()`
- `set_scope(double*, int, bool)`
- `set_zdata(std::complex<double>*, int)`
- `debug::log(debug::level_e, char const*, char const*, int, char const*, ...)`
- `debug::mask`
- `debug::level`
- `Cserial::SetDTR(bool)`
- `Cserial::SetRTS(bool)`
- `Cserial::OpenPort()`
- `Cserial::ClosePort()`
- `Cserial::Cserial()`
- `Cserial::~Cserial()`
- `waterfall::powerDensity(double, double)`
- `_bHighSpeed`
- `_bHistory`
- `_cbq`
- `_progStatus`
- `_progdefaults`
- `_rigio`
- `_trx_state`
- `_use_Nav`
- `_wf`

Settings read: `progStatus.VIEWER_rttysquelch`, `progStatus.WKFSK_baud`, `progStatus.WKFSK_mode`, `progStatus.WKFSK_stopbits`, `progStatus.WK_online`, `progStatus.afconoff`, `progStatus.carrier`, `progStatus.nanoFSK_online`, `progStatus.rtty_filter_changed`, `progStatus.shaped_rtty`, `progStatus.show_channels`, `progStatus.sldrSquelchValue`, `progStatus.sqlonoff`, `progdefaults.ITA2`, `progdefaults.LowFreqCutoff`, `progdefaults.PreferXhairScope`, `progdefaults.PseudoFSK`, `progdefaults.RTTY_BW`, `progdefaults.RTTYsweetspot`, `progdefaults.StartAtSweetSpot`, `progdefaults.SynopAdifDecoding`, `progdefaults.SynopInterleaved`, `progdefaults.SynopKmlDecoding`, `progdefaults.TTY_LTRS`, `progdefaults.UOSrx`, `progdefaults.UOStx`, `progdefaults.VIEWERchannels`, `progdefaults.VIEWERtimeout`, `progdefaults.flrig_fsk_baud`, `progdefaults.flrig_fsk_idles`, `progdefaults.flrig_fsk_stopbits`, `progdefaults.fsk_STOPBITS`, `progdefaults.fsk_on_dtr`, `progdefaults.fsk_port`, `progdefaults.fsk_reverse`, `progdefaults.fsk_shares_port`, `progdefaults.fsk_shift_on_space`, `progdefaults.report_when_visible`, `progdefaults.rtty_afcspeed`, `progdefaults.rtty_autocount`, `progdefaults.rtty_autocrlf`, `progdefaults.rtty_baud`, `progdefaults.rtty_bits`, `progdefaults.rtty_crcrlf`, `progdefaults.rtty_custom_shift`, `progdefaults.rtty_cwi`, `progdefaults.rtty_demodulator`, `progdefaults.rtty_parity`, `progdefaults.rtty_shift`, `progdefaults.rtty_stop`, `progdefaults.rx_lowercase`, `progdefaults.softRTTY`, `progdefaults.true_scope`, `progdefaults.useFSK`, `progdefaults.use_FLRIG_FSK`
