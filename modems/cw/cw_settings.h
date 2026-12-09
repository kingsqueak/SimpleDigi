// cw_settings.h -- every setting the CW modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of the store (host/settings_table.inc): modem_decode
// --check-registry compares them.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// What fldigi's CW read and this one does not:
// - the sweet spot (CWsweetspot, StartAtSweetSpot) and the carrier saved in
//   the program state, which only chose where the modem started: a host sets
//   the carrier with set_freq() right after init();
// - the pretone, which the host sends (host/txout.h);
// - the keying of a transmitter's key line or keyer (DTR/RTS on a serial,
//   CAT or PTT port, WinKeyer, nanoIO, Kenwood/Elecraft, Icom and Yaesu CAT
//   keying, FLRIG, a GPIO line) and their timing tests, which need hardware
//   no host here has; with them CWkeycomp, CATkeying_compensation,
//   CW_cal_speed and the key line settings;
// - the QSK signal on the right audio channel (QSK, QSKamp, QSKfrequency):
//   a host sends one channel. QSKshape and QSKrisetime are still read: they
//   shape the keying edges and the shortest pause at the start and the end;
//   CWpost is the silence at the end of the transmission (S4j; fldigi read
//   it only beside the QSK signal);
// - fldigi's multi-channel CW viewer, which listened on fixed 100 Hz slots:
//   the scanner here (view_cw.h) is new, finds the signals itself, and reads
//   VIEWER_cwsquelch and VIEWERtimeout; VIEWERchannels is not used for CW;
// - the speed keys of fldigi's window (one faster, slower, the default speed,
//   defCWspeed), which wrote CWspeed;
// - CWupper and CWlower, which the decoder overwrote with its own thresholds
//   at each sample before reading them: they are members of the modem now;
// - CW_use_paren, which only made the Morse table be built again, with
//   nothing in it that depends on it.
#ifndef _CW_SETTINGS_H
#define _CW_SETTINGS_H

#include "context.h"

struct CwSettings {
	// transmit speed and timing
	double CWspeed = 18;                 // also where receive speed tracking starts
	double CWfarnsworth = 15;
	bool   CWusefarnsworth = false;
	double CWwordsworth = 15;
	bool   CWusewordsworth = false;
	double CWdash2dot = 3.0;
	double CWweight = 0.0;
	double CWrisetime = 4.0;
	int    QSKshape = 0;                 // 0 Hanning, 1 Blackman
	double QSKrisetime = 4.0;
	double CWpre = 4.0;
	double CWpost = 4.0;
	// receive
	int    CWbandwidth = 150;
	int    CW_fillen = 2;                // 0=128, 1=256, 2=512, 3=1024 taps
	bool   CWtrack = true;
	bool   CWnarrow = true;              // the narrow filter that finds and follows the station (cw_rx.h)
	bool   CWuseSOMdecoding = false;
	int    cwrx_attack = 1;
	int    cwrx_decay = 1;
	int    CW_noise = '*';
	bool   CW_prosign_display = false;
	bool   rx_lowercase = false;         // the echo of a word space only
	// the scanner (view_cw), for the signal browser
	double VIEWER_cwsquelch = 12.0;      // a signal's peak over its noise, dB
	int    VIEWERtimeout = 300;          // a row goes this long after its last text, s
	// the Morse table (morse.cxx)
	std::string CW_prosigns = "=~<>%+&{}";
	bool   CW_apostrophe = true;
	bool   CW_quote = true;
	bool   CW_dollar_sign = true;
	bool   CW_open_paren = true;
	bool   CW_close_paren = true;
	bool   CW_colon = true;
	bool   CW_semi_colon = true;
	bool   CW_underscore = true;
	bool   CW_at_symbol = true;
	bool   CW_exclamation = true;
	bool   A_umlaut = true;
	bool   A_aelig = false;
	bool   A_ring = true;
	bool   C_cedilla = true;
	bool   E_grave = true;
	bool   E_acute = true;
	bool   O_acute = false;
	bool   O_umlaut = true;
	bool   O_slash = false;
	bool   N_tilde = true;
	bool   U_umlaut = true;
	bool   U_circ = false;
};

static const simpledigi::SettingDecl cw_setting_decls[] = {
	SD_SETTING(CwSettings, CWspeed, "Transmit speed (WPM)"),
	SD_SETTING(CwSettings, CWfarnsworth, "Speed for Farnsworth timing (WPM)"),
	SD_SETTING(CwSettings, CWusefarnsworth, "Use Farnsworth timing"),
	SD_SETTING(CwSettings, CWwordsworth, "Speed for wordsworth timing (WPM)"),
	SD_SETTING(CwSettings, CWusewordsworth, "Use Wordsworth timing"),
	SD_SETTING(CwSettings, CWdash2dot, "Dash to dot ratio"),
	SD_SETTING(CwSettings, CWweight, "Add 'weight' to CW elements"),
	SD_SETTING(CwSettings, CWrisetime, "Leading and trailing edge rise times (milliseconds)"),
	SD_SETTING(CwSettings, QSKshape, "Edge shape: 0 Hanning (raised cosine), 1 Blackman"),
	SD_SETTING(CwSettings, QSKrisetime, "Shortest pause at the start and silence at the end (milliseconds)"),
	SD_SETTING(CwSettings, CWpre, "Pre-keydown timing (milliseconds)"),
	SD_SETTING(CwSettings, CWpost, "Silence at the end of the transmission (milliseconds)"),
	SD_SETTING(CwSettings, CWbandwidth, "Filter bandwidth (Hz)"),
	SD_SETTING(CwSettings, CW_fillen, "CW FIR receive filter length in samples; 0=128, 1=256, 2=512, 3=1024"),
	SD_SETTING(CwSettings, CWtrack, "Automatic receive speed tracking"),
	SD_SETTING(CwSettings, CWnarrow, "Narrow filter that finds and follows the station"),
	SD_SETTING(CwSettings, CWuseSOMdecoding, "Self Organizing Map decoding"),
	SD_SETTING(CwSettings, cwrx_attack, "Detector attack: 0 slow, 1 medium, 2 fast"),
	SD_SETTING(CwSettings, cwrx_decay, "Detector decay: 0 slow, 1 medium, 2 fast"),
	SD_SETTING(CwSettings, CW_noise, "use CW_noise character to display invalid CW decodes"),
	SD_SETTING(CwSettings, CW_prosign_display, "Display decoded prosign as assigned short cut key"),
	SD_SETTING(CwSettings, rx_lowercase, "Print Rx in lowercase for CW, RTTY, CONTESTIA and THROB"),
	SD_SETTING(CwSettings, VIEWER_cwsquelch, "Signal Viewer squelch (dB)"),
	SD_SETTING(CwSettings, VIEWERtimeout, "Signal Viewer inactivity timeout (to clear text)"),
	SD_SETTING(CwSettings, CW_prosigns, "CW prosigns BT AA AS AR SK KN INT HM VE"),
	SD_SETTING(CwSettings, CW_apostrophe, "encode/decode apostrophe character"),
	SD_SETTING(CwSettings, CW_quote, "encode/decode quote character"),
	SD_SETTING(CwSettings, CW_dollar_sign, "encode/decode dollar_sign character"),
	SD_SETTING(CwSettings, CW_open_paren, "encode/decode open_paren character"),
	SD_SETTING(CwSettings, CW_close_paren, "encode/decode close_paren character"),
	SD_SETTING(CwSettings, CW_colon, "encode/decode colon character"),
	SD_SETTING(CwSettings, CW_semi_colon, "encode/decode semi_colon character"),
	SD_SETTING(CwSettings, CW_underscore, "encode/decode underscore character"),
	SD_SETTING(CwSettings, CW_at_symbol, "encode/decode at_symbol character"),
	SD_SETTING(CwSettings, CW_exclamation, "encode/decode exclamation character"),
	SD_SETTING(CwSettings, A_umlaut, "Use Ä extended CW character"),
	SD_SETTING(CwSettings, A_aelig, "Use Æ extended CW character"),
	SD_SETTING(CwSettings, A_ring, "Use Å extended CW character"),
	SD_SETTING(CwSettings, C_cedilla, "Use Ç extended CW character"),
	SD_SETTING(CwSettings, E_grave, "Use È extended CW character"),
	SD_SETTING(CwSettings, E_acute, "Use É extended CW character"),
	SD_SETTING(CwSettings, O_acute, "Use Ó extended CW character"),
	SD_SETTING(CwSettings, O_umlaut, "Use Ö extended CW character"),
	SD_SETTING(CwSettings, O_slash, "Use Ø extended CW character"),
	SD_SETTING(CwSettings, N_tilde, "Use Ñ extended CW character"),
	SD_SETTING(CwSettings, U_umlaut, "Use Ü extended CW character"),
	SD_SETTING(CwSettings, U_circ, "Use Û extended CW character"),
};
enum { CW_SETTING_COUNT = sizeof cw_setting_decls / sizeof *cw_setting_decls };

#endif
