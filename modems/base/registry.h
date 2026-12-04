// registry.h -- the modes the engine can run.
//
// Each modem directory has a register.cxx that lists the modes its modem
// class runs and adds them here with SIMPLEDIGI_REGISTER_MODES. Nothing else
// lists modes: adding a modem needs no edit to a central table. fldigi's
// global mode_info[] table, which RSID and modem_decode still read for a
// mode's short name, is filled from these entries (registry.cxx).
#ifndef SIMPLEDIGI_REGISTRY_H
#define SIMPLEDIGI_REGISTRY_H

#include <vector>
#include "globals.h"

namespace simpledigi {

class Modem;
struct ModemContext;

struct mode_entry {
	trx_mode    mode;          // fldigi mode number (globals.h)
	const char *name;          // short name, e.g. "BPSK31", "OLIVIA-8/500" (fldigi's sname)
	const char *long_name;     // fldigi's display name, e.g. "BPSK-31"
	const char *log_name;      // fldigi's adif_name (what fldigi writes in its own log)
	const char *adif_mode;     // ADIF MODE, e.g. "PSK"
	const char *adif_submode;  // ADIF SUBMODE, e.g. "PSK31"; may be ""
	const char *vid_name;      // short id used in the video (waterfall text) ID
	double      bandwidth;     // Hz, as the modem reports it at default settings
	double      flush_s;       // seconds of silence a recording needs after its end
	                           // before the decoder has printed everything (long interleavers)
	// The factory: a modem (docs/MODERNISING.md) is made with the context it
	// will live in, and a host may make several at once.
	Modem    *(*make)(trx_mode, const ModemContext &);
	// The mode only receives (none does now; JTTY did until S6b); left out of an entry: false.
	bool        receive_only;
	// Where the signal's middle is above the carrier, Hz; left out: 0 (the
	// carrier is the middle, as in fldigi). JTTY's carrier is its lowest
	// tone, as WSJT-X gives its frequencies: 46.875 Hz below the middle.
	double      centre_hz;
};

// Adds n entries; called from static initialisers (SIMPLEDIGI_REGISTER_MODES).
void register_modes(const mode_entry *entries, int n);

// All registered modes, sorted by mode number.
const std::vector<const mode_entry *> &all_modes();

// By name, ignoring case; '_' matches '/' so that corpus file names
// ("OLIVIA-8_500") find "OLIVIA-8/500". 0 when not found.
const mode_entry *find_mode(const char *name);
const mode_entry *find_mode(trx_mode mode);

struct registrar {
	template <int N> registrar(const mode_entry (&e)[N]) { register_modes(e, N); }
};

} // namespace simpledigi

#define SIMPLEDIGI_REGISTER_MODES(table) \
	static const simpledigi::registrar simpledigi_registrar_##table(table)

#endif
