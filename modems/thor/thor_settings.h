// thor_settings.h -- every setting the THOR modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// fldigi's THOR also read the sweet spot settings and the carrier saved in
// the program state, to choose where to start in init(): a host sets the
// carrier with set_freq() right after init(), so they are not read here.
// Nor are thor_avatar_image_file and the avatar folder: fldigi loaded the
// avatar it sends from that file (a macro, m_thor_send_avatar); a host hands
// the picture to thor::send_avatar() instead. THOR_PATHS is in the store but
// fldigi never read it ("currently unused"); the number of paths follows
// slowcpu.
#ifndef _THOR_SETTINGS_H
#define _THOR_SETTINGS_H

#include <string>
#include "context.h"

struct ThorSettings {
	double      THOR_BW = 2.0;              // receive filter width, relative to the signal's
	bool        THOR_FILTER = true;         // filter before decoding
	std::string THORsecText = "";           // sent while there is nothing to send; empty: the program's name
	double      THOR_RISETIME = 4.0;        // raised cosine edges of each tone (ms)
	double      ThorCWI = 0.0;              // CW interference threshold
	bool        THOR_PREAMBLE = true;       // detect the preamble and flush the receive pipeline
	bool        THOR_SOFTSYMBOLS = true;    // soft-symbol decoding
	bool        THOR_SOFTBITS = true;       // soft-bit decoding
	bool        slowcpu = true;             // 3 paths and 4 extra tones instead of 5 and 9
	bool        softTHOR = true;            // soft start and stop
	int         SoftStart = 100;            // their length (ms): THOR sends a tone for the stop
	bool        Pskmails2nreport = false;   // PSKmail's S/N report

	// Not settings: fldigi's program state, fixed at what it is in SimpleDigi.
	// There is no PSKmail (fldigi: the globals mailserver and mailclient), and
	// THOR's debug log is off (fldigi: progStatus.thordebug, set by no control).
	bool        mailserver = false;
	bool        mailclient = false;
	bool        thordebug = false;
};

static const simpledigi::SettingDecl thor_setting_decls[] = {
	SD_SETTING(ThorSettings, THOR_BW, "Filter bandwidth factor (bandwidth relative to signal width)"),
	SD_SETTING(ThorSettings, THOR_FILTER, "Enable filtering before decoding"),
	SD_SETTING(ThorSettings, THORsecText, "Secondary text (sent during keyboard idle times)"),
	SD_SETTING(ThorSettings, THOR_RISETIME, "Leading/trailing edge raised cosine"),
	SD_SETTING(ThorSettings, ThorCWI, "CWI threshold (CWI detection and suppression)"),
	SD_SETTING(ThorSettings, THOR_PREAMBLE, "Detect THOR preamble (and flush Rx pipeline)"),
	SD_SETTING(ThorSettings, THOR_SOFTSYMBOLS, "Enable Soft-symbol decoding"),
	SD_SETTING(ThorSettings, THOR_SOFTBITS, "Enable Soft-bit decoding"),
	SD_SETTING(ThorSettings, slowcpu, "Disable expensive processing in some decoders"),
	SD_SETTING(ThorSettings, softTHOR, "Enable for THOR modems"),
	SD_SETTING(ThorSettings, SoftStart, "(1 - cos(x)) shaping of signal start over SoftStart milliseconds"),
	SD_SETTING(ThorSettings, Pskmails2nreport, "Send s2n report to pskmail client/server"),
};
enum { THOR_SETTING_COUNT = sizeof thor_setting_decls / sizeof *thor_setting_decls };

#endif
