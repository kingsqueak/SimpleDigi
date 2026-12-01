// Modes the scamp modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "scamp.h"

static modem *make(trx_mode m) { return new scamp(m); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory[, trailing silence s]
	{ MODE_SCAMPFSK, "SCAMPFSK",       "SCAMPFSK",    "MFSK",           "MFSK",    "SCAMPFSK",       "SCFSK",      133.3, make },
	{ MODE_SCAMPOOK, "SCAMPOOK",       "SCAMPOOK",    "MFSK",           "MFSK",    "SCAMPOOK",       "SCOOK",       62.5, make },
	{ MODE_SCFSKFST, "SCFSKFST",       "SCFSKFST",    "MFSK",           "MFSK",    "SCFSKFST",       "SFFST",      333.3, make },
	{ MODE_SCFSKSLW, "SCFSKSLW",       "SCFSKSLW",    "MFSK",           "MFSK",    "SCFSKSLW",       "SFSLW",       69.4, make },
	{ MODE_SCOOKSLW, "SCOOKSLW",       "SCOOKSLW",    "MFSK",           "MFSK",    "SCOOKSLW",       "SOSLW",       27.8, make },
	{ MODE_SCFSKVSL, "SCFSKVSL",       "SCFSKVSL",    "MFSK",           "MFSK",    "SCFSKVSL",       "SFVSL",       34.7, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
