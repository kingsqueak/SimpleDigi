// Modes the feld (Hellschreiber) modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "feld.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new feld(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, old factory, trailing silence, factory
	{ MODE_FELDHELL, "FELDHELL", "Feld Hell",    "HELL", "HELL", "",         "HELL",    245, 0, 0, make },
	{ MODE_SLOWHELL, "SLOWHELL", "Slow Hell",    "HELL", "HELL", "SLOWHELL", "SHLL", 30.625, 0, 0, make },
	{ MODE_HELLX5,   "HELLX5",   "Feld Hell X5", "HELL", "HELL", "HELLX5",   "HLX5",   1225, 0, 0, make },
	{ MODE_HELLX9,   "HELLX9",   "Feld Hell X9", "HELL", "HELL", "HELLX9",   "HLX9",   2205, 0, 0, make },
	{ MODE_FSKH245,  "FSKH245",  "FSK Hell-245", "HELL", "HELL", "FSKH245",  "FSKHL", 122.5, 0, 0, make },
	{ MODE_FSKH105,  "FSKH105",  "FSK Hell-105", "HELL", "HELL", "FSKH105",  "H105",     55, 0, 0, make },
	{ MODE_HELL80,   "HELL80",   "Hell 80",      "HELL", "HELL", "HELL80",   "HL80",    300, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
