# Hooks: what each modem needs from the rest of the program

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
| MT63 | 0 (+1 stub-header call) | `Fl::awake` |
| DominoEX | 3 (+1 header) | `put_sec_char`, `set_scope`, `set_video`; `tcidigi_version.h` |
| Throb | 0 | |
| NAVTEX / SITOR-B | 5 (+4 stub headers) | `start_tx`, `QsoHelper` (3 members), `powerDensityMaximum` |
| SCAMP | 0 (+2) | `redraw_marker`, `Viewer.h` contents; needs RTTY built |
| RTTY | 20 | keying outputs, `Cserial`, `MilliSleep`, `set_zdata`, `bHighSpeed`; plus SYNOP |
| Packet | not built | see below |

## Services the engine must provide (not hooks the modem calls out to)

- **Spectrum service** (`waterfall` in the PoC): `sig_data`, `powerDensity(f, bw)`, `powerDensityMaximum`, `Pwr(i)`, `Carrier()`, `Reverse()`, `USB()`, `rfcarrier()`. The modems use it for squelch, AFC and signal search. The shim computes it from the 8 kHz input with an 8192-point FFT.
- **Sample-rate conversion** to `modem->get_samplerate()` (11025 Hz for five DominoEX modes).
- **Receive loop order**: `rx_process(modem rate)`, then the spectrum.
- **A few seconds of trailing silence** after the end of a recording, for MT63 long-interleave modes.
- **Settings**: `progdefaults` (the real defaults come from `configuration.h`'s `CONFIG_LIST`) and `progStatus`; the fields each modem reads are listed below.
- **Transmit**: `get_tx_char()` supplies text, `TXscard->Write` takes audio; `put_echo_char` reports sent characters.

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

No new function or global, but three dependencies worth knowing:
(1) `view_scamp.cxx` (SCAMP's multi-channel viewer, like `viewpsk` for PSK) uses
`rtty::numshifts`, so **SCAMP links only with the RTTY modem built**; (2)
`waterfall::redraw_marker()` (repaint the carrier marker; a no-op here), (3) `Viewer.h`
must bring in `viewpsk.h` for `NULLFREQ` and declare `dlgViewer`, as the real header
does (the stand-in `confdialog.h` includes `Viewer.h` for the same reason). Uses
the RTTY settings (`rtty_*`, `RTTY_BW`, ...) for its viewer. `synop.h` is only included.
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
