// mfsk_settings.h -- every setting the MFSK modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// fldigi's MFSK also read the sweet spot settings and the carrier saved in
// the program state, to choose where to start in init(): a host sets the
// carrier with set_freq() right after init(), so they are not read here.
// Nor is PicsDir, the folder fldigi saved received pictures in: a received
// picture leaves as image events, and whoever handles them stores it.
#ifndef _MFSK_SETTINGS_H
#define _MFSK_SETTINGS_H

#include "context.h"

struct MfskSettings {
	int  mfsk_avg = 32;               // AFC low pass time constant (symbols)
	bool softMFSK = true;             // soft start and stop
	int  SoftStart = 100;             // their length (ms): MFSK sends zeros for as long after its end
	bool Pskmails2nreport = false;    // PSKmail's S/N report

	// Not settings: fldigi's program state, fixed at what it is in SimpleDigi.
	// There is no PSKmail (fldigi: the globals mailserver and mailclient), and
	// no XML-RPC speed test (fldigi: the modem's XMLRPC_CPS_TEST).
	bool mailserver = false;
	bool mailclient = false;
	bool XMLRPC_CPS_TEST = false;
};

static const simpledigi::SettingDecl mfsk_setting_decls[] = {
	SD_SETTING(MfskSettings, mfsk_avg, "MFSK modem afc low pass filter time constant"),
	SD_SETTING(MfskSettings, softMFSK, "Enable for MFSK modems"),
	SD_SETTING(MfskSettings, SoftStart, "(1 - cos(x)) shaping of signal start over SoftStart milliseconds"),
	SD_SETTING(MfskSettings, Pskmails2nreport, "Send s2n report to pskmail client/server"),
};
enum { MFSK_SETTING_COUNT = sizeof mfsk_setting_decls / sizeof *mfsk_setting_decls };

#endif
