// Modes the fsq modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "fsq.h"

// fldigi creates one FSQ modem at start-up and its code compares
// active_modem with fsq_modem (modem.cxx); the newest one made is that one.
static modem *make(trx_mode m) { fsq_modem = new fsq(m); return fsq_modem; }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory
	{ MODE_FSQ, "FSQ", "FSQ", "FSQ", "FSQ", "", "FSQ", 290, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
