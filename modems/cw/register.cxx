// Modes the cw modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "cw.h"

// cw is modernised (docs/MODERNISING.md): it is made with its context, and
// a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new cw(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_CW, "CW",             "CW",          "CW",             "CW",      "",               "CW",           150, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
