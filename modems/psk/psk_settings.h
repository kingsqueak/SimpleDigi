// psk_settings.h -- every setting the PSK modem, its scanner (viewpsk) and
// its signal evaluator (pskeval) read.
//
// The names are fldigi's (they are the keys of the settings file), and the
// type and default of each are those of the store (host/settings_table.inc):
// modem_decode --check-registry compares them.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
#ifndef _PSK_SETTINGS_H
#define _PSK_SETTINGS_H

#include "context.h"

struct PskSettings {
	// ---- declared: a host can set these (psk_setting_decls below) --------
	bool   softPSK = false;
	int    SearchRange = 50;
	bool   pskpilot = false;
	double pilot_power = -30.0;
	double ACQsn = 9.0;
	// BPSK and PSK-R bits read against a reference averaged over the last
	// symbols, locked to the carrier, instead of against the last symbol
	// alone (code review 2026-12-07, IQ#8). Off: fldigi's receiver.
	bool   PSKcoherent = true;
	int    VIEWERchannels = 30;
	int    VIEWERtimeout = 300;
	// The scanner's squelch in dB (fldigi: progStatus.VIEWER_psksquelch, the
	// signal browser's slider). SimpleDigi: -3, the lowest, not fldigi's 3,
	// so that stations near the noise are listed (viewpsk's envelope test
	// keeps other modes out).
	double VIEWER_psksquelch = -3.0;

	// ---- not declared: fldigi's program state, fixed at what it is in
	// SimpleDigi. No host can change these; the code that tests them is kept.
	// There is no PSKmail (fldigi: the globals mailserver and mailclient),
	// so its settings are not settings here (they changed nothing; S4h,
	// 2026-12-03, took them out of the table): fixed at fldigi's defaults.
	bool   mailserver = false;
	bool   mailclient = false;
	double PSKsweetspot = 1500;
	bool   Pskmails2nreport = false;
	bool   PSKmailSweetSpot = false;
	int    ServerOffset = 50;
	int    ServerCarrier = 1500;
	int    ServerAFCrange = 25;
	double ServerACQsn = 9.0;
	// fldigi: progStatus.psk8DCDShortFlag, an 8PSK preamble of at most 96 symbols.
	bool   psk8DCDShortFlag = false;
	// The scanner runs. fldigi: !progdefaults.report_when_visible ||
	// dlgViewer->visible() || progStatus.show_channels, and not bHistory.
	// Here report_when_visible is false (its default) and nothing replays
	// history, so that is true.
	bool   scanner_runs = true;
	// The signal browser keeps a station's text after its signal has gone
	// (fldigi-qt: psk_browser_keeps_text()): the channel searches again
	// VPSK_DECODEHOLD (15 s) after its signal has gone, its text stays until
	// VIEWERtimeout. SimpleDigi: true. Without it a channel that had read a
	// moment of noise, or the end of a station, kept its place for the whole
	// VIEWERtimeout (300 s) without searching, sitting a few hertz off
	// whatever came there next: a station 12 dB under the noise arriving in
	// such a place went unlisted for five minutes.
	bool   browser_keeps_text = true;
	// fldigi's test signal window: third-order products added to the
	// transmitted shape (test_signal_window visible and btn_imd_on), at
	// xmtimd dB. There is no such window: off.
	bool   imd_test = false;
	double imd_test_db = 0;
};

static const simpledigi::SettingDecl psk_setting_decls[] = {
	SD_SETTING(PskSettings, softPSK, "Soft start of a PSK transmission"),
	SD_SETTING(PskSettings, SearchRange, "PSK signal acquisition search range (Hz)"),
	SD_SETTING(PskSettings, pskpilot, "Vestigial pilot tone on = 1, off = 0"),
	SD_SETTING(PskSettings, pilot_power, "Pilot tone relative power level"),
	SD_SETTING(PskSettings, ACQsn, "PSK signal acquisition S/N (dB)"),
	SD_SETTING(PskSettings, PSKcoherent, "BPSK read against the carrier, not the last symbol"),
	SD_SETTING(PskSettings, VIEWERchannels, "Number of Signal Viewer Channels"),
	SD_SETTING(PskSettings, VIEWERtimeout, "Signal Viewer inactivity timeout (to clear text)"),
	SD_SETTING(PskSettings, VIEWER_psksquelch, "Signal Viewer squelch (dB)"),
};
enum { PSK_SETTING_COUNT = sizeof psk_setting_decls / sizeof *psk_setting_decls };

#endif
