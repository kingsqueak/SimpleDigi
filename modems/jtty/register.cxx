// Modes the jtty modem runs, added to the mode registry (modems/base/registry.h).
// JTTY is new in WSJT-X 3.3, not an fldigi mode: the ADIF mode and submode
// are WSJT-X's (logbook/AdifQso.cpp: MFSK, JTTY); bandwidth is the modem's
// (four tones 31.25 Hz apart).
#include "registry.h"
#include "jtty.h"

static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new jtty_modem(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, trailing silence, factory,
//	receive only, the signal's middle above the carrier
//	(7 s of silence: a message not ended by its sender expires three frames after its last one;
//	the carrier is the lowest of the four tones, 31.25 Hz apart, as in WSJT-X)
	{ MODE_JTTY, "JTTY", "JTTY", "JTTY", "MFSK", "JTTY", "JTTY", 125, 7, make, false, 1.5 * 31.25 },
};
SIMPLEDIGI_REGISTER_MODES(modes);
