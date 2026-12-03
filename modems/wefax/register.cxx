// Modes the wefax modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "wefax.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new wefax(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, trailing silence s, factory
	{ MODE_WEFAX_576, "WEFAX576", "WEFAX-IOC576", "WEFAXIOC576", "FAX", "", "FX576", 800, 0, make },
	{ MODE_WEFAX_288, "WEFAX288", "WEFAX-IOC288", "WEFAXIOC288", "FAX", "", "FX288", 800, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
