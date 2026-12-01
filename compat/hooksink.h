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
	// Transmit text: -3 is GET_TX_CHAR_ETX (nothing more to send).
	virtual int  tx_char() { return -3; }
};

extern HookSink *hook_sink;   // 0 = nobody listening

} // namespace simpledigi
#endif
