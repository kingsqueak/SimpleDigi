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
	// False when the sink has no picture open (it ended one itself, at a
	// change of mode for instance): a source of open-ended pictures (Hell)
	// then starts a new one before its next row.
	virtual bool image_active() { return true; }
	virtual void cw_speed(double wpm) {}                                   // CW: measured receive speed
	// RSID heard: fldigi mode number, audio Hz, whether it marks the end of a
	// transmission, and whether fldigi would now switch to that mode.
	virtual void rsid(int mode, int freq, bool eot, bool switch_requested) {}
	// SigID: a signal identified in the passband.
	virtual void sigid(int mode, const char *label, double freq, int confidence) {}
	// Group C (Hell, FSQ, IFKP, WEFAX): pictures of other kinds, grey rows.
	// kind: IMAGE_PICTURE (as image_start), IMAGE_HELL (each row is one received
	// Hell column, first-received pixel first; width = pixels a column; height 0:
	// rows keep coming while the modem runs), IMAGE_FAX (one row per fax line).
	enum { IMAGE_PICTURE, IMAGE_HELL, IMAGE_FAX };
	virtual void image_start_kind(int kind, int width, int height) { image_start(width, height); }
	// One row of 8-bit grey pixels. The default hands it on as RGB.
	virtual void image_row_grey(int row, int width, const unsigned char *grey)
	{
		unsigned char rgb[3 * 4096];
		if (width > 4096) width = 4096;
		for (int i = 0; i < width; i++) rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = grey[i];
		image_row(row, width, rgb);
	}
	// A message from a modem's own protocol (FSQ, IFKP): directed text, a
	// station heard, a reply the protocol asks the host to send, a file or
	// picture request. kind names it ("fsq.reply", "heard", ...); fields are
	// key/value pairs (nfields pairs: fields[2i] key, fields[2i+1] value).
	// The modem never transmits by itself: a reply is a request to the host.
	//
	// A field whose key starts with "_" is not a field of the protocol but
	// something about the message itself, for the host to put where it
	// belongs (docs/PROTOCOL.md, rx.message): "_audioHz" where in the audio
	// it was, "_snrDb" its S/N in 2500 Hz, "_slotStartMs" and "_periodMs" the
	// time slot it was sent in (Unix ms, ms), "_dtS" how much later than the
	// slot's start it began, "_replaces" the messageId it corrects.
	virtual void message(const char *kind, const char *text, const char *const *fields, int nfields) {}
	// A slot protocol has handed over every message of the slot that started
	// at slot_start_ms (Unix ms) and lasts period_ms.
	virtual void message_slot(const char *protocol, double slot_start_ms, double period_ms) {}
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
