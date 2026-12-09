// listener.h -- what a host hands RSID and SigID, which do not decode a
// signal but listen beside a decoder: the modem they listen beside, where
// what they hear goes, and (RSID) where its tones go when it sends.
//
// fldigi's code asked the global active_modem, and reported through the
// program's UI functions (notify_rsid, note_sigid, put_status). Here the
// host owns one of these for the decoder RSID and SigID listen beside, and
// changes `modem` when that decoder changes mode. Nothing here is global,
// and no fldigi header is included.
#ifndef SIMPLEDIGI_LISTENER_H
#define SIMPLEDIGI_LISTENER_H
#include "context.h"

namespace simpledigi {

class Modem;

struct ListenerContext {
	// The decoder's modem: its carrier, mode, sample rate and reverse, which
	// RSID and SigID read as they go. Set before the first audio arrives.
	Modem     *modem = 0;
	// What they heard: EventSink::rsid() and sigid(), and RSID's status() and
	// both one's log() lines. Null: nobody is told.
	EventSink *events = 0;
	// RSID's tones, written between the modem's own audio. Null: they go nowhere.
	TxAudio   *tx_audio = 0;
	// Makes a modem of a mode in the context given, as the registry's
	// entries do: SigID's trial decoders (sigid/trials.h), which decode a
	// signal it cannot name from its look alone. Null: no trials.
	Modem    *(*make_modem)(int mode, const ModemContext &ctx) = 0;
};

} // namespace simpledigi
#endif
