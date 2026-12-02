// Modes the mt63 modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "mt63.h"

// mt63 is modernised (docs/MODERNISING.md): it is made with its context,
// and a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new mt63(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_MT63_500S,  "MT63-500S",      "MT63-500S",   "MT63-500S",      "MT63",    "",               "MT63-500S",      500, 0, 8.0, make },
	{ MODE_MT63_500L,  "MT63-500L",      "MT63-500L",   "MT63-500L",      "MT63",    "",               "MT63-500L",      500, 0, 8.0, make },
	{ MODE_MT63_1000S, "MT63-1KS",       "MT63-1000S",  "MT63-1KS",       "MT63",    "",               "MT63 1KS",     1000, 0, 8.0, make },
	{ MODE_MT63_1000L, "MT63-1KL",       "MT63-1000L",  "MT63-1KL",       "MT63",    "",               "MT63 1KL",     1000, 0, 8.0, make },
	{ MODE_MT63_2000S, "MT63-2KS",       "MT63-2000S",  "MT63-2KS",       "MT63",    "",               "MT63 2KS",     2000, 0, 8.0, make },
	{ MODE_MT63_2000L, "MT63-2KL",       "MT63-2000L",  "MT63-2KL",       "MT63",    "",               "MT63 2KL",     2000, 0, 8.0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
