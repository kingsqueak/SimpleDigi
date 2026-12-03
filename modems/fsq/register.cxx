// Modes the fsq modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "fsq.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new fsq(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, old factory, trailing silence, factory
	{ MODE_FSQ, "FSQ", "FSQ", "FSQ", "FSQ", "", "FSQ", 290, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
