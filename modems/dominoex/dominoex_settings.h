// dominoex_settings.h -- every setting the DominoEX modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// fldigi's DominoEX also read the sweet spot settings and the carrier saved in
// the program state, to choose where to start in init(): a host sets the
// carrier with set_freq() right after init(), so they are not read here.
// DOMINOEX_PATHS is in the store but fldigi never read it ("currently
// unused"); the number of paths follows slowcpu.
#ifndef _DOMINOEX_SETTINGS_H
#define _DOMINOEX_SETTINGS_H

#include <string>
#include "context.h"

struct DominoexSettings {
	double      DOMINOEX_BW = 2.0;        // receive filter width, relative to the signal's
	std::string secText = "";             // sent while there is nothing to send; empty: the program's name
	bool        DOMINOEX_FILTER = true;   // filter before decoding
	bool        DOMINOEX_FEC = false;     // MultiPSK-compatible FEC
	double      DomCWI = 0.0;             // CW interference threshold
	bool        slowcpu = true;           // 3 paths and 4 extra tones instead of 5 and 9
	bool        softDOMINOEX = true;      // soft start and stop
	int         SoftStart = 100;          // their length (ms): DominoEX sends a tone for the stop
};

static const simpledigi::SettingDecl dominoex_setting_decls[] = {
	SD_SETTING(DominoexSettings, DOMINOEX_BW, "Filter bandwidth factor (bandwidth relative to signal width)"),
	SD_SETTING(DominoexSettings, secText, "Secondary text (sent during keyboard idle times)"),
	SD_SETTING(DominoexSettings, DOMINOEX_FILTER, "Enable filtering before decoding"),
	SD_SETTING(DominoexSettings, DOMINOEX_FEC, "Enable MultiPSK-compatible FEC"),
	SD_SETTING(DominoexSettings, DomCWI, "CWI threshold (CWI detection and suppression)"),
	SD_SETTING(DominoexSettings, slowcpu, "Disable expensive processing in some decoders"),
	SD_SETTING(DominoexSettings, softDOMINOEX, "Enable for DOMINOEX modems"),
	SD_SETTING(DominoexSettings, SoftStart, "(1 - cos(x)) shaping of signal start over SoftStart milliseconds"),
};
enum { DOMINOEX_SETTING_COUNT = sizeof dominoex_setting_decls / sizeof *dominoex_setting_decls };

#endif
