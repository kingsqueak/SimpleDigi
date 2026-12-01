// Modes the cw modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "cw.h"

static modem *make(trx_mode m) { (void)m; return new cw(); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory[, trailing silence s]
	{ MODE_CW, "CW",             "CW",          "CW",             "CW",      "",               "CW",           150, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
