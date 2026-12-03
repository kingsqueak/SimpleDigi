// Modes the ifkp modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "ifkp.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new ifkp(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, old factory, trailing silence, factory
	{ MODE_IFKP, "IFKP", "IFKP", "IFKP", "IFKP", "", "IFKP", 386, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
