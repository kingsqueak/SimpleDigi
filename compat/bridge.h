// bridge.h -- the context interfaces (modems/base/context.h) built on the
// globals the shim still has, for as long as modems that use those globals
// run beside modernised ones.
//
// A host that runs both kinds (the engine, modem_decode) takes what it needs
// from here to fill a ModemContext. When the last modem is modernised the
// settings and the spectrum get their own homes and this file goes, with the
// shim.
#ifndef SIMPLEDIGI_BRIDGE_H
#define SIMPLEDIGI_BRIDGE_H
#include "context.h"
#include "modem_api.h"

namespace simpledigi {

// fldigi's settings (progdefaults), by the names in configuration.h.
SettingsSource &global_settings();
// The shim's spectrum service: the waterfall stand-in `wf`, looked up at
// each call, so this may be taken before wf is made.
Spectrum &global_spectrum();
// Events to the shim's UI hooks (put_rx_char, put_status, ...). Those collect
// text for modem_decode, and hand on to hook_sink when an engine listens.
EventSink &shim_events();
// Transmit text from the shim's get_tx_char().
TxText &shim_tx_text();

// The modem RSID and SigID listen beside and ask about (its carrier, mode,
// sample rate): decoder 0's, modernised or not. Set by the host whenever it
// changes modem. fldigi's code asked active_modem, which is only set while
// decoder 0 runs an unmodernised modem.
extern Modem *main_modem;
// Transmit audio from RSID (its tones go out with the modem's audio). A host
// that transmits with a modernised modem sets main_tx to its transmit audio
// sink; when it is 0 the audio goes through active_modem as in fldigi.
extern TxAudio *main_tx;
void main_tx_write(double *buf, int len);

} // namespace simpledigi
#endif
