// Modes the mfsk modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "mfsk.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new mfsk(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_MFSK8,    "MFSK8",          "MFSK-8",      "MFSK8",          "MFSK",    "MFSK8",          "MK 8",       242.2, 0, 0, make },
	{ MODE_MFSK16,   "MFSK16",         "MFSK-16",     "MFSK16",         "MFSK",    "MFSK16",         "MK16",       234.4, 0, 0, make },
	{ MODE_MFSK32,   "MFSK32",         "MFSK-32",     "MFSK32",         "MFSK",    "MFSK32",         "MK32",       468.8, 0, 0, make },
	{ MODE_MFSK4,    "MFSK4",          "MFSK-4",      "MFSK4",          "MFSK",    "MFSK4",          "MK 4",       121.1, 0, 0, make },
	{ MODE_MFSK11,   "MFSK11",         "MFSK-11",     "MFSK11",         "MFSK",    "MFSK11",         "MK11",       161.5, 0, 0, make },
	{ MODE_MFSK22,   "MFSK22",         "MFSK-22",     "MFSK22",         "MFSK",    "MFSK22",         "MK22",         323, 0, 0, make },
	{ MODE_MFSK31,   "MFSK31",         "MFSK-31",     "MFSK31",         "MFSK",    "MFSK31",         "MK31",       218.8, 0, 0, make },
	{ MODE_MFSK64,   "MFSK64",         "MFSK-64",     "MFSK64",         "MFSK",    "MFSK64",         "MK64",       937.5, 0, 0, make },
	{ MODE_MFSK128,  "MFSK128",        "MFSK-128",    "MFSK128",        "MFSK",    "MFSK128",        "MK128",       1875, 0, 0, make },
	{ MODE_MFSK64L,  "MFSK64L",        "MFSK-64L",    "MFSK64L",        "MFSK",    "MFSK64",         "MK64L",      937.5, 0, 6.0, make },
	{ MODE_MFSK128L, "MFSK128L",       "MFSK-128L",   "MFSK128L",       "MFSK",    "MFSK128",        "MK128L",      1875, 0, 6.0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
