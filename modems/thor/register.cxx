// Modes the thor modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "thor.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new thor(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_THORMICRO, "THORM",          "THOR Micro",  "THOR-M",         "THOR",    "",               "THM",           36, 0, 0, make },
	{ MODE_THOR4,     "THOR4",          "THOR 4",      "THOR4",          "THOR",    "",               "TH4",        140.6, 0, 6.0, make },
	{ MODE_THOR5,     "THOR5",          "THOR 5",      "THOR5",          "THOR",    "",               "TH5",        193.8, 0, 6.0, make },
	{ MODE_THOR8,     "THOR8",          "THOR 8",      "THOR8",          "THOR",    "",               "TH8",        281.3, 0, 0, make },
	{ MODE_THOR11,    "THOR11",         "THOR 11",     "THOR11",         "THOR",    "",               "TH11",       193.8, 0, 0, make },
	{ MODE_THOR16,    "THOR16",         "THOR 16",     "THOR16",         "THOR",    "",               "TH16",       281.3, 0, 0, make },
	{ MODE_THOR22,    "THOR22",         "THOR 22",     "THOR22",         "THOR",    "",               "TH22",       387.6, 0, 0, make },
	{ MODE_THOR25,    "THOR25",         "THOR 25",     "THOR25",         "THOR",    "",               "TH25",         450, 0, 0, make },
	{ MODE_THOR32,    "THOR32",         "THOR 32",     "THOR32",         "THOR",    "",               "TH32",       562.5, 0, 0, make },
	{ MODE_THOR44,    "THOR44",         "THOR 44",     "THOR44",         "THOR",    "",               "TH44",       775.2, 0, 0, make },
	{ MODE_THOR56,    "THOR56",         "THOR 56",     "THOR56",         "THOR",    "",               "TH56",       993.1, 0, 0, make },
	{ MODE_THOR25x4,  "THOR25x4",       "THOR 25 x4",  "THOR-25X4",      "THOR",    "",               "TH25",        1800, 0, 0, make },
	{ MODE_THOR50x1,  "THOR50x1",       "THOR 50 x1",  "THOR-50X1",      "THOR",    "",               "TH51",         900, 0, 0, make },
	{ MODE_THOR50x2,  "THOR50x2",       "THOR 50 x2",  "THOR-50X2",      "THOR",    "",               "TH52",        1800, 0, 0, make },
	{ MODE_THOR100,   "THOR100",        "THOR 100",    "THOR-100",       "THOR",    "",               "TH100",       1800, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
