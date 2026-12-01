// Modes the throb modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "throb.h"

static modem *make(trx_mode m) { return new throb(m); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory[, trailing silence s]
	{ MODE_THROB1,  "THROB1",         "Throb 1",     "THRB",           "THRB",    "",               "TB1",           64, make },
	{ MODE_THROB2,  "THROB2",         "Throb 2",     "THRB",           "THRB",    "",               "TB2",           64, make },
	{ MODE_THROB4,  "THROB4",         "Throb 4",     "THRB",           "THRB",    "",               "TB4",          128, make },
	{ MODE_THROBX1, "THRBX1",         "ThrobX 1",    "THRBX",          "THRB",    "THRBX",          "TX1",         78.1, make },
	{ MODE_THROBX2, "THRBX2",         "ThrobX 2",    "THRBX",          "THRB",    "THRBX",          "TX2",         78.1, make },
	{ MODE_THROBX4, "THRBX4",         "ThrobX 4",    "THRBX",          "THRB",    "THRBX",          "TX4",        156.3, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
