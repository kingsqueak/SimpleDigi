// hooksink.h -- where the shim's UI hooks go when an engine is listening.
//
// The unmodified modems call fldigi's UI functions (put_rx_char, put_status,
// set_phase, ...). compat/shim.cxx defines those; each one also calls the
// sink installed here, if any. modem_decode installs none. The engine
// installs one that turns every call into a typed event (docs/INTERFACE.md).
//
// A new hook added to the shim should get a function here with an empty
// default body, so that existing sinks keep compiling.
#ifndef SIMPLEDIGI_HOOKSINK_H
#define SIMPLEDIGI_HOOKSINK_H
#include <complex>
#include <cstddef>

namespace simpledigi {

struct HookSink {
	enum { TEXT_RX, TEXT_ECHO, TEXT_SECONDARY };          // text(): channel
	enum { STATUS_MAIN, STATUS_1, STATUS_2, STATUS_MODE }; // status(): slot. STATUS_MODE: the mode label as a
	                                                       // modem words it (put_MODEstatus with text)
	enum { SCOPE_TRACE = 2, SCOPE_VIDEO = 3 };            // scope(): kind

	virtual ~HookSink() {}
	virtual void text(int channel, unsigned int c, int style) {}
	virtual void status(int slot, const char *msg, double timeout_s, bool dim) {}
	virtual void mode_status(int mode) {}
	virtual void metric(double m) {}
	virtual void frequency(double hz) {}
	virtual void bandwidth(int hz) {}
	virtual void phase(double phase, double quality, bool highlight) {}
	virtual void scope(int kind, const double *data, int len, bool autoscale) {}
	virtual void scope_xy(const std::complex<double> *data, int len) {}
	virtual void channel_char(int channel, int freq, char c) {}
	virtual void channel_clear(int channel) {}
	virtual void log(int level, const char *func, const char *msg) {}
	// Received pictures (MFSK, THOR): start, then rows of RGB (3 bytes a pixel), then end.
	virtual void image_start(int width, int height) {}
	virtual void image_row(int row, int width, const unsigned char *rgb) {}
	virtual void image_end(int rows_received, int height) {}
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
