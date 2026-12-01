// Modes the rtty modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "rtty.h"

static modem *make(trx_mode m) { return new rtty(m); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory[, trailing silence s]
	{ MODE_RTTY, "RTTY",           "RTTY",        "RTTY",           "RTTY",    "",               "RY",           170, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
