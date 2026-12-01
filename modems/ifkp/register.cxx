// Modes the ifkp modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include <fstream>
#include "registry.h"
#include "ifkp.h"

// fldigi creates one IFKP modem at start-up; its code compares active_modem
// with ifkp_modem (modem.cxx). The newest one made is that one.
static modem *make(trx_mode m) { ifkp_modem = new ifkp(m); return ifkp_modem; }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, factory
	{ MODE_IFKP, "IFKP", "IFKP", "IFKP", "IFKP", "", "IFKP", 386, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
