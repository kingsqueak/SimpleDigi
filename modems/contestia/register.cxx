// Modes the contestia modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "contestia.h"

// contestia is modernised (docs/MODERNISING.md): it is made with its context,
// and a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new contestia(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_CONTESTIA,         "CONTESTIA",      "Contestia",   "CONTESTI",       "CONTESTI", "",               "CT",           438, 0, 10.0, make },
	{ MODE_CONTESTIA_4_125,   "Cont-4/125",     "Cont4-125",   "CONTESTI4/125",  "CONTESTI", "",               "CT4/125",       94, 0, 10.0, make },
	{ MODE_CONTESTIA_4_250,   "Cont-4/250",     "Cont4-250",   "CONTESTI4/250",  "CONTESTI", "",               "CT4/250",      188, 0, 10.0, make },
	{ MODE_CONTESTIA_4_500,   "Cont-4/500",     "Cont4-500",   "CONTESTI4/500",  "CONTESTI", "",               "CT4/500",      375, 0, 10.0, make },
	{ MODE_CONTESTIA_4_1000,  "Cont-4/1K",      "Cont4-1K",    "CONTESTI4/1000", "CONTESTI", "",               "CT4/1K",       750, 0, 10.0, make },
	{ MODE_CONTESTIA_4_2000,  "Cont-4/2K",      "Cont4-2K",    "CONTESTI4/2000", "CONTESTI", "",               "CT4/2K",      1500, 0, 10.0, make },
	{ MODE_CONTESTIA_8_125,   "Cont-8/125",     "Cont8-125",   "CONTESTI8/125",  "CONTESTI", "",               "CT8/125",      110, 0, 10.0, make },
	{ MODE_CONTESTIA_8_250,   "Cont-8/250",     "Cont8-250",   "CONTESTI8/250",  "CONTESTI", "",               "CT8/250",      219, 0, 10.0, make },
	{ MODE_CONTESTIA_8_500,   "Cont-8/500",     "Cont8-500",   "CONTESTI8/500",  "CONTESTI", "",               "CT8/500",      438, 0, 10.0, make },
	{ MODE_CONTESTIA_8_1000,  "Cont-8/1K",      "Cont8-1K",    "CONTESTI8/1000", "CONTESTI", "",               "CT8/1K",       875, 0, 10.0, make },
	{ MODE_CONTESTIA_8_2000,  "Cont-8/2K",      "Cont8-2K",    "CONTESTI8/2000", "CONTESTI", "",               "CT8/2K",      1750, 0, 10.0, make },
	{ MODE_CONTESTIA_16_250,  "Cont-16/250",    "Cont16-250",  "CONTESTI16/250", "CONTESTI", "",               "CT16/250",      235, 0, 10.0, make },
	{ MODE_CONTESTIA_16_500,  "Cont-16/500",    "Cont16-500",  "CONTESTI16/500", "CONTESTI", "",               "CT16/500",      469, 0, 10.0, make },
	{ MODE_CONTESTIA_16_1000, "Cont-16/1K",     "Cont16-1K",   "CONTESTI16/1000", "CONTESTI", "",               "CT16/1K",      938, 0, 10.0, make },
	{ MODE_CONTESTIA_16_2000, "Cont-16/2K",     "Cont16-2K",   "CONTESTI16/2000", "CONTESTI", "",               "CT16/2K",     1875, 0, 10.0, make },
	{ MODE_CONTESTIA_32_1000, "Cont-32/1K",     "Cont32-1K",   "CONTESTI32/1000", "CONTESTI", "",               "CT32/1K",      969, 0, 10.0, make },
	{ MODE_CONTESTIA_32_2000, "Cont-32/2K",     "Cont32-2K",   "CONTESTI32/2000", "CONTESTI", "",               "CT32/2K",     1938, 0, 10.0, make },
	{ MODE_CONTESTIA_64_500,  "Cont-64/500",    "Cont64-500",  "CONTESTI64/500", "CONTESTI", "",               "CT64/500",      493, 0, 10.0, make },
	{ MODE_CONTESTIA_64_1000, "Cont-64/1K",     "Cont64-1K",   "CONTESTI64/1000", "CONTESTI", "",               "CT64/1K",      985, 0, 10.0, make },
	{ MODE_CONTESTIA_64_2000, "Cont-64/2K",     "Cont64-2K",   "CONTESTI64/2000", "CONTESTI", "",               "CT64/2K",     1969, 0, 10.0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
