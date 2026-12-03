// Modes the olivia modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "olivia.h"

// olivia is modernised (docs/MODERNISING.md): it is made with its context,
// and a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new olivia(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_OLIVIA,         "OLIVIA",         "OLIVIA",      "OLIVIA",         "OLIVIA",  "",               "OL",           438, 0, 10.0, make },
	{ MODE_OLIVIA_4_125,   "OLIVIA-4/125",   "OL 4-125",    "OLIVIA 4/125",   "OLIVIA",  "OLIVIA 4/125",   "OL4/125",       94, 0, 10.0, make },
	{ MODE_OLIVIA_4_250,   "OLIVIA-4/250",   "OL 4-250",    "OLIVIA 4/250",   "OLIVIA",  "OLIVIA 4/250",   "OL4/250",      188, 0, 10.0, make },
	{ MODE_OLIVIA_4_500,   "OLIVIA-4/500",   "OL 4-500",    "OLIVIA 4/500",   "OLIVIA",  "OLIVIA 4/500",   "OL4/500",      375, 0, 10.0, make },
	{ MODE_OLIVIA_4_1000,  "OLIVIA-4/1K",    "OL 4-1K",     "OLIVIA 4/1K",    "OLIVIA",  "OLIVIA 4/1K",    "OL4/1K",       750, 0, 10.0, make },
	{ MODE_OLIVIA_4_2000,  "OLIVIA-4/2K",    "OL 4-2K",     "OLIVIA 4/2K",    "OLIVIA",  "OLIVIA 4/2K",    "OL4/2K",      1500, 0, 10.0, make },
	{ MODE_OLIVIA_8_125,   "OLIVIA-8/125",   "OL 8-125",    "OLIVIA 8/125",   "OLIVIA",  "OLIVIA 8/125",   "OL8/125",      110, 0, 10.0, make },
	{ MODE_OLIVIA_8_250,   "OLIVIA-8/250",   "OL 8-250",    "OLIVIA 8/250",   "OLIVIA",  "OLIVIA 8/250",   "OL8/250",      219, 0, 10.0, make },
	{ MODE_OLIVIA_8_500,   "OLIVIA-8/500",   "OL 8-500",    "OLIVIA 8/500",   "OLIVIA",  "OLIVIA 8/500",   "OL8/500",      438, 0, 10.0, make },
	{ MODE_OLIVIA_8_1000,  "OLIVIA-8/1K",    "OL 8-1K",     "OLIVIA 8/1K",    "OLIVIA",  "OLIVIA 8/1K",    "OL8/1K",       875, 0, 10.0, make },
	{ MODE_OLIVIA_8_2000,  "OLIVIA-8/2K",    "OL 8-2K",     "OLIVIA 8/2K",    "OLIVIA",  "OLIVIA 8/2K",    "OL8/1K",      1750, 0, 10.0, make },
	{ MODE_OLIVIA_16_500,  "OLIVIA-16/500",  "OL 16-500",   "OLIVIA 16/500",  "OLIVIA",  "OLIVIA 16/500",  "OL16/500",      469, 0, 10.0, make },
	{ MODE_OLIVIA_16_1000, "OLIVIA-16/1K",   "OL 16-1K",    "OLIVIA 16/1K",   "OLIVIA",  "OLIVIA 16/1K",   "OL16/1K",      938, 0, 10.0, make },
	{ MODE_OLIVIA_16_2000, "OLIVIA-16/2K",   "OL 16-2K",    "OLIVIA 16/2K",   "OLIVIA",  "OLIVIA 16/2K",   "OL16/2K",     1875, 0, 10.0, make },
	{ MODE_OLIVIA_32_1000, "OLIVIA-32/1K",   "OL 32-1K",    "OLIVIA 32/1K",   "OLIVIA",  "OLIVIA 32/1K",   "OL32/1K",      969, 0, 10.0, make },
	{ MODE_OLIVIA_32_2000, "OLIVIA-32/2K",   "OL 32-2K",    "OLIVIA 32/2K",   "OLIVIA",  "OLIVIA 32/2K",   "OL32/2K",     1938, 0, 10.0, make },
	{ MODE_OLIVIA_64_500,  "OLIVIA-64/500",  "OL 64-500",   "OLIVIA 64/500",  "OLIVIA",  "",               "OL64/500",      493, 0, 10.0, make },
	{ MODE_OLIVIA_64_1000, "OLIVIA-64/1K",   "OL 64-1K",    "OLIVIA 64/1K",   "OLIVIA",  "",               "OL64/1K",      985, 0, 10.0, make },
	{ MODE_OLIVIA_64_2000, "OLIVIA-64/2K",   "OL 64-2K",    "OLIVIA 64/2K",   "OLIVIA",  "",               "OL64/2K",     1969, 0, 10.0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
