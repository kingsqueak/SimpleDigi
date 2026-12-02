// Modes the dominoex modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "dominoex.h"

// dominoex is modernised (docs/MODERNISING.md): it is made with its context,
// and a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new dominoex(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_DOMINOEXMICRO, "DOMEXM",         "DominoEX Micro", "DOMINO",         "DOMINO",  "",               "DM M",          36, 0, 0, make },
	{ MODE_DOMINOEX4,     "DOMEX4",         "DominoEX 4",  "DOMINO",         "DOMINO",  "",               "DM 4",       140.6, 0, 0, make },
	{ MODE_DOMINOEX5,     "DOMEX5",         "DominoEX 5",  "DOMINO",         "DOMINO",  "",               "DM 5",       193.8, 0, 0, make },
	{ MODE_DOMINOEX8,     "DOMEX8",         "DominoEX 8",  "DOMINO",         "DOMINO",  "",               "DM 8",       281.3, 0, 0, make },
	{ MODE_DOMINOEX11,    "DOMX11",         "DominoEX 11", "DOMINO",         "DOMINO",  "",               "DM11",       193.8, 0, 0, make },
	{ MODE_DOMINOEX16,    "DOMX16",         "DominoEX 16", "DOMINO",         "DOMINO",  "",               "DM16",       281.3, 0, 0, make },
	{ MODE_DOMINOEX22,    "DOMX22",         "DominoEX 22", "DOMINO",         "DOMINO",  "",               "DM22",       387.6, 0, 0, make },
	{ MODE_DOMINOEX44,    "DOMX44",         "DominoEX 44", "DOMINO",         "DOMINO",  "",               "DM44",      1550.4, 0, 0, make },
	{ MODE_DOMINOEX88,    "DOMX88",         "DominoEX 88", "DOMINO",         "DOMINO",  "",               "DM88",      1550.4, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
