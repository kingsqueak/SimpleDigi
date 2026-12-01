// Modes the dominoex modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "dominoex.h"

static modem *make(trx_mode m) { return new dominoex(m); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory[, trailing silence s]
	{ MODE_DOMINOEXMICRO, "DOMEXM",         "DominoEX Micro", "DOMINO",         "DOMINO",  "",               "DM M",          36, make },
	{ MODE_DOMINOEX4,     "DOMEX4",         "DominoEX 4",  "DOMINO",         "DOMINO",  "",               "DM 4",       140.6, make },
	{ MODE_DOMINOEX5,     "DOMEX5",         "DominoEX 5",  "DOMINO",         "DOMINO",  "",               "DM 5",       193.8, make },
	{ MODE_DOMINOEX8,     "DOMEX8",         "DominoEX 8",  "DOMINO",         "DOMINO",  "",               "DM 8",       281.3, make },
	{ MODE_DOMINOEX11,    "DOMX11",         "DominoEX 11", "DOMINO",         "DOMINO",  "",               "DM11",       193.8, make },
	{ MODE_DOMINOEX16,    "DOMX16",         "DominoEX 16", "DOMINO",         "DOMINO",  "",               "DM16",       281.3, make },
	{ MODE_DOMINOEX22,    "DOMX22",         "DominoEX 22", "DOMINO",         "DOMINO",  "",               "DM22",       387.6, make },
	{ MODE_DOMINOEX44,    "DOMX44",         "DominoEX 44", "DOMINO",         "DOMINO",  "",               "DM44",      1550.4, make },
	{ MODE_DOMINOEX88,    "DOMX88",         "DominoEX 88", "DOMINO",         "DOMINO",  "",               "DM88",      1550.4, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
