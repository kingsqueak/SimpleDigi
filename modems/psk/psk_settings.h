// psk_settings.h -- every setting the PSK modem, its scanner (viewpsk) and
// its signal evaluator (pskeval) read.
//
// The names are fldigi's (they are the keys of the settings file), and the
// type and default of each are those of compat/fldigi/configuration.h:
// modem_decode --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
#ifndef _PSK_SETTINGS_H
#define _PSK_SETTINGS_H

#include "context.h"

struct PskSettings {
	// ---- declared: a host can set these (psk_setting_decls below) --------
	double PSKsweetspot = 1500;         // PSKmail only here: where a server goes back to
	bool   softPSK = false;
	int    SearchRange = 50;
	bool   pskpilot = false;
	double pilot_power = -30.0;
	double ACQsn = 9.0;
	bool   Pskmails2nreport = false;
	bool   PSKmailSweetSpot = false;
	int    ServerOffset = 50;
	int    ServerCarrier = 1500;
	int    ServerAFCrange = 25;
	double ServerACQsn = 9.0;
	int    VIEWERchannels = 30;
	int    VIEWERtimeout = 300;

	// ---- not declared: fldigi's program state, fixed at what it is in
	// SimpleDigi. No host can change these; the code that tests them is kept.
	// There is no PSKmail (fldigi: the globals mailserver and mailclient).
	bool   mailserver = false;
	bool   mailclient = false;
	// The scanner's squelch (fldigi: progStatus.VIEWER_psksquelch, the
	// signal browser's slider). Both hosts set it to 3.0.
	double VIEWER_psksquelch = 3.0;
	// fldigi: progStatus.psk8DCDShortFlag, an 8PSK preamble of at most 96 symbols.
	bool   psk8DCDShortFlag = false;
	// The scanner runs. fldigi: !progdefaults.report_when_visible ||
	// dlgViewer->visible() || progStatus.show_channels, and not bHistory.
	// Here report_when_visible is false (its default) and nothing replays
	// history, so that is true.
	bool   scanner_runs = true;
	// The signal browser keeps a station's text after its signal has gone
	// (fldigi-qt: psk_browser_keeps_text()). No browser here: false.
	bool   browser_keeps_text = false;
	// fldigi's test signal window: third-order products added to the
	// transmitted shape (test_signal_window visible and btn_imd_on), at
	// xmtimd dB. There is no such window: off.
	bool   imd_test = false;
	double imd_test_db = 0;
};

static const simpledigi::SettingDecl psk_setting_decls[] = {
	SD_SETTING(PskSettings, PSKsweetspot, "Default tracking point for all other modems (Hz)"),
	SD_SETTING(PskSettings, softPSK, "Soft start of a PSK transmission"),
	SD_SETTING(PskSettings, SearchRange, "PSK signal acquisition search range (Hz)"),
	SD_SETTING(PskSettings, pskpilot, "Vestigial pilot tone on = 1, off = 0"),
	SD_SETTING(PskSettings, pilot_power, "Pilot tone relative power level"),
	SD_SETTING(PskSettings, ACQsn, "PSK signal acquisition S/N (dB)"),
	SD_SETTING(PskSettings, Pskmails2nreport, "Send s2n report to pskmail client/server"),
	SD_SETTING(PskSettings, PSKmailSweetSpot, "Reset to carrier when no signal is present"),
	SD_SETTING(PskSettings, ServerOffset, "Listen for signals within this range (Hz)"),
	SD_SETTING(PskSettings, ServerCarrier, "Default PSKMail listen / transmit frequency"),
	SD_SETTING(PskSettings, ServerAFCrange, "Limit AFC movement to this range (Hz)"),
	SD_SETTING(PskSettings, ServerACQsn, "Acquisition S/N (dB)"),
	SD_SETTING(PskSettings, VIEWERchannels, "Number of Signal Viewer Channels"),
	SD_SETTING(PskSettings, VIEWERtimeout, "Signal Viewer inactivity timeout (to clear text)"),
};
enum { PSK_SETTING_COUNT = sizeof psk_setting_decls / sizeof *psk_setting_decls };

#endif
