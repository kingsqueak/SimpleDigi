// rtty_settings.h -- every setting the RTTY modem and its scanner
// (view_rtty) read.
//
// The names are fldigi's (they are the keys of the settings file), and the
// type and default of each are those of the store (host/settings_table.inc):
// modem_decode --check-registry compares them.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
#ifndef _RTTY_SETTINGS_H
#define _RTTY_SETTINGS_H

#include "context.h"

struct RttySettings {
	// ---- declared: a host can set these (rtty_setting_decls below) -------
	int    rtty_shift = 3;              // index into rtty::SHIFT; past its end: rtty_custom_shift
	int    rtty_custom_shift = 450;
	int    rtty_baud = 1;               // index into rtty::BAUD: 45.45 (since S4h; was 45)
	int    rtty_bits = 0;               // index into rtty::BITS
	int    rtty_parity = 0;             // rtty::RTTY_PARITY
	int    rtty_stop = 1;               // 0: 1, 1: 1.5, 2: 2 stop bits
	bool   rtty_framing = true;         // whole-frame receiver (rtty_framer.h); off: fldigi's
	int    rtty_cwi = 0;                // 0: both tones, 1: mark only, 2: space only
	int    rtty_afcspeed = 1;           // 0: slow, 1: normal, 2: fast
	bool   rtty_crcrlf = false;
	bool   rtty_autocrlf = true;
	int    rtty_autocount = 72;
	bool   ITA2 = false;
	bool   UOSrx = true;
	bool   UOStx = true;
	bool   rx_lowercase = false;
	bool   softRTTY = false;
	int    TTY_LTRS = 2;
	bool   true_scope = true;
	int    VIEWERchannels = 30;
	int    VIEWERtimeout = 300;
	// The scanner's squelch in dB (fldigi: progStatus.VIEWER_rttysquelch,
	// the signal browser's slider). SimpleDigi: with a host that measures
	// the noise, the least S/N of each tone in a band a baud wide; -12, the
	// lowest, as PSK's (fldigi: 0). Below about -3 the scanner's own test
	// against the noise decides (view_rtty::opens).
	double VIEWER_rttysquelch = -12.0;

	// ---- not declared: fldigi's program state, fixed at what it is in
	// SimpleDigi. No host can change these; the code that tests them is kept.
	// fldigi: progStatus.shaped_rtty, the "shaped" transmit of the RTTY
	// settings tab. progStatus is all zeros in both hosts: false.
	bool   shaped_rtty = false;
	// fldigi: the setting PseudoFSK, a keying tone on the right channel of
	// the sound card. The radio takes one channel here (TCI); fldigi's
	// stereo path also skipped the soft start, which no one meant: off.
	bool   PseudoFSK = false;
	// The scanner runs. fldigi: !progdefaults.report_when_visible ||
	// dlgViewer->visible() || progStatus.show_channels, and not bHistory.
	// Here report_when_visible is false (its default) and nothing replays
	// history, so that is true.
	bool   scanner_runs = true;
	// The signal browser keeps a station's text after its signal has gone
	// (fldigi-qt: psk_browser_keeps_text()): the channel searches again
	// VRTTY_DECODEHOLD (15 s) after its signal has gone, its text stays until
	// VIEWERtimeout. SimpleDigi: true, as in PSK. Without it a channel that
	// had read a 0.3 s blip, or the end of a station, kept its slot for the
	// whole VIEWERtimeout (300 s) without searching: a station arriving
	// 60 Hz away in that slot went unlisted for five minutes, however strong.
	bool   browser_keeps_text = true;
	// fldigi: bHighSpeed, set by a receive loop that replays history at
	// speed. There is none here.
	bool   high_speed = false;
};

static const simpledigi::SettingDecl rtty_setting_decls[] = {
	SD_SETTING(RttySettings, rtty_shift, "Carrier shift (Hz): 0: 23; 1: 85; 2: 160; 3: 170; 4: 182; 5: 200; 6: 240; 7: 350; 8: 425; 9: 850; 10: custom"),
	SD_SETTING(RttySettings, rtty_custom_shift, "Custom shift (Hz)"),
	SD_SETTING(RttySettings, rtty_baud, "Carrier baud rate: 0: 45; 1: 45.45; 2: 50; 3: 56; 4: 75; 5: 100; 6: 110; 7: 150; 8: 200; 9: 300"),
	SD_SETTING(RttySettings, rtty_bits, "Bits per character: 0: 5 (baudot); 1: 7 (ascii); 2: 8 (ascii)"),
	SD_SETTING(RttySettings, rtty_parity, "Parity: 0: none; 1: even; 2: odd; 3: zero; 4: one"),
	SD_SETTING(RttySettings, rtty_stop, "Stop bits: 0: 1; 1: 1.5; 2: 2"),
	SD_SETTING(RttySettings, rtty_framing, "Find whole characters"),
	SD_SETTING(RttySettings, rtty_cwi, "Selective decoding of mark/space tones: 0 both, 1 mark only, 2 space only"),
	SD_SETTING(RttySettings, rtty_afcspeed, "AFC tracking speed: 0: slow; 1: normal; 2: fast"),
	SD_SETTING(RttySettings, rtty_crcrlf, "Use \"CR CR LF\" for \"CR LF\""),
	SD_SETTING(RttySettings, rtty_autocrlf, "Automatically add CRLF after `page width' characters"),
	SD_SETTING(RttySettings, rtty_autocount, "Page width for RTTYAUTOCRLF"),
	SD_SETTING(RttySettings, ITA2, "Use ITA2 shift if true"),
	SD_SETTING(RttySettings, UOSrx, "Revert to unshifted chars on a space (RX)"),
	SD_SETTING(RttySettings, UOStx, "Revert to unshifted chars on a space (TX)"),
	SD_SETTING(RttySettings, rx_lowercase, "Print Rx in lowercase for CW, RTTY, CONTESTIA and THROB"),
	SD_SETTING(RttySettings, softRTTY, "Soft start of an RTTY transmission"),
	SD_SETTING(RttySettings, TTY_LTRS, "0 to 10, number of LTRS bytes send at beginning of xmt"),
	SD_SETTING(RttySettings, true_scope, "XY scope: the mark and space signals (true) or pseudo M/S signals (false)"),
	SD_SETTING(RttySettings, VIEWERchannels, "Number of Signal Viewer Channels"),
	SD_SETTING(RttySettings, VIEWERtimeout, "Signal Viewer inactivity timeout (to clear text)"),
	SD_SETTING(RttySettings, VIEWER_rttysquelch, "Signal Viewer squelch (dB)"),
};
enum { RTTY_SETTING_COUNT = sizeof rtty_setting_decls / sizeof *rtty_setting_decls };

#endif
