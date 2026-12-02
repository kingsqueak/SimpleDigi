// Modes the scamp modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "scamp.h"

// scamp is modernised (docs/MODERNISING.md): it is made with its context, and
// a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new scamp(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_SCAMPFSK, "SCAMPFSK",       "SCAMPFSK",    "MFSK",           "MFSK",    "SCAMPFSK",       "SCFSK",      133.3, 0, 0, make },
	{ MODE_SCAMPOOK, "SCAMPOOK",       "SCAMPOOK",    "MFSK",           "MFSK",    "SCAMPOOK",       "SCOOK",       62.5, 0, 0, make },
	{ MODE_SCFSKFST, "SCFSKFST",       "SCFSKFST",    "MFSK",           "MFSK",    "SCFSKFST",       "SFFST",      333.3, 0, 0, make },
	{ MODE_SCFSKSLW, "SCFSKSLW",       "SCFSKSLW",    "MFSK",           "MFSK",    "SCFSKSLW",       "SFSLW",       69.4, 0, 0, make },
	{ MODE_SCOOKSLW, "SCOOKSLW",       "SCOOKSLW",    "MFSK",           "MFSK",    "SCOOKSLW",       "SOSLW",       27.8, 0, 0, make },
	{ MODE_SCFSKVSL, "SCFSKVSL",       "SCFSKVSL",    "MFSK",           "MFSK",    "SCFSKVSL",       "SFVSL",       34.7, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
