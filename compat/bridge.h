// bridge.h -- the context interfaces (modems/base/context.h) built on the
// globals the shim still has, for as long as modems that use those globals
// run beside modernised ones.
//
// A host (the engine, modem_decode) takes what it needs from here to fill a
// ModemContext. The settings have their own home since S4d (the host's
// SettingsStore, host/settings_store.h), the spectrum since S4e (the host's
// AudioSpectrum, host/audio_spectrum.h); when the events and the transmit
// text have one too, this file goes, with the shim.
#ifndef SIMPLEDIGI_BRIDGE_H
#define SIMPLEDIGI_BRIDGE_H
#include "context.h"
#include "modem_api.h"

namespace simpledigi {

// Events to the shim's UI hooks (put_rx_char, put_status, ...). Those collect
// text for modem_decode, and hand on to hook_sink when an engine listens.
EventSink &shim_events();
// Transmit text from the shim's get_tx_char().
TxText &shim_tx_text();

// The modem RSID and SigID listen beside and ask about (its carrier, mode,
// sample rate): decoder 0's. Set by the host whenever it changes modem.
// fldigi's code asked active_modem, which went with fldigi's modem class.
extern Modem *main_modem;
// Transmit audio from RSID (its tones go out with the modem's audio). A host
// that transmits sets main_tx to its transmit audio sink; when it is 0 RSID's
// tones go nowhere.
extern TxAudio *main_tx;
void main_tx_write(double *buf, int len);

} // namespace simpledigi
#endif
