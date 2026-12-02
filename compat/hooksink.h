// hooksink.h -- where the shim's UI hooks go when an engine is listening.
//
// The unmodified modems call fldigi's UI functions (put_rx_char, put_status,
// set_phase, ...). compat/shim.cxx defines those; each one also calls the
// sink installed here, if any. modem_decode installs none. The engine
// installs one that turns every call into a typed event (docs/INTERFACE.md).
//
// A new hook added to the shim should get a function with an empty default
// body (in EventSink when a modernised modem could report it too), so that
// existing sinks keep compiling.
#ifndef SIMPLEDIGI_HOOKSINK_H
#define SIMPLEDIGI_HOOKSINK_H
#include <complex>
#include <cstddef>
#include "context.h"

namespace simpledigi {

// Everything a modem reports is an EventSink call (modems/base/context.h): a
// modernised modem is handed one, the unmodified ones reach the same calls
// through the shim's hooks. What is here on top of that is what only the
// shim has to say.
struct HookSink : EventSink {
	virtual void mode_status(int mode) {}
	virtual void cw_speed(double wpm) {}                                   // CW: measured receive speed
	// RSID heard: fldigi mode number, audio Hz, whether it marks the end of a
	// transmission, and whether fldigi would now switch to that mode.
	virtual void rsid(int mode, int freq, bool eot, bool switch_requested) {}
	// SigID: a signal identified in the passband.
	virtual void sigid(int mode, const char *label, double freq, int confidence) {}
	// Transmit text. The rule every sink must keep: the text, then
	// GET_TX_CHAR_ETX (-3) ONCE, then GET_TX_CHAR_NODATA (-1) for ever. A sink
	// that goes on answering ETX makes NAVTEX build a string without end.
	// This default has no text: ETX once, then NODATA.
	virtual int  tx_char() { if (tx_ended) return -1; tx_ended = true; return -3; }
	bool tx_ended = false;   // a host clears it when a new transmission starts
	// Transmit audio from the modem (TXscard->Write), at the modem's sample
	// rate. True: the sink took it (or threw it away) and the shim keeps
	// nothing. A sink may block here to pace the modem, but must always return.
	virtual bool tx_audio(const double *samples, size_t n) { return false; }
	// The shim is about to stop the process (one of its limits was hit).
	virtual void fatal(const char *what) {}
};

extern HookSink *hook_sink;   // 0 = nobody listening

} // namespace simpledigi
#endif
