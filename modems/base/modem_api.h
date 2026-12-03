// modem_api.h -- a modem as its host sees it: the calls a host makes.
//
// Two kinds of modem stand behind this interface while milestone 4 lasts:
//   modem                  fldigi's base class (modem.h), for the modems not
//                          yet modernised. It reaches the world through
//                          globals, so a process can run one of them.
//   simpledigi::ModemBase  the base class of a modernised modem
//                          (modem_base.h). It reaches the world through the
//                          ModemContext it was made with, so a host can run
//                          as many as it likes.
// A host holds simpledigi::Modem pointers and need not know which is which.
//
// The names and signatures are fldigi's, so that fldigi's modem class
// satisfies the interface as it stands.
#ifndef SIMPLEDIGI_MODEM_API_H
#define SIMPLEDIGI_MODEM_API_H
#include "globals.h"   // trx_mode and the mode numbers; nothing else of it is used

namespace simpledigi {

class Modem {
public:
	virtual ~Modem() {}

	// ---- life cycle, in the order a host calls them --------------------
	virtual void init() = 0;        // once the modem is the one in use (again)
	virtual void rx_init() = 0;     // each time receiving starts
	virtual void tx_init() = 0;     // each time a transmission starts
	virtual void restart() = 0;     // a setting changed
	virtual void shutdown() = 0;    // another modem takes its place
	// The host has changed a value in the settings view. A modem that keeps
	// its own copy reads it again here. The host calls restart() after it.
	virtual void settings_changed() {}

	// ---- audio -----------------------------------------------------------
	// Receive: at most 512 samples at get_samplerate().
	virtual int  rx_process(const double *samples, int len) = 0;
	virtual void rx_flush() = 0;
	// Transmit: makes some audio and writes it to the transmit audio sink.
	// A negative return: the modem has sent its ending.
	virtual int  tx_process() = 0;
	virtual void set_stopflag(bool) = 0;   // true: end the transmission at the next chance
	// Send a picture (MFSK, THOR): w x h pixels, RGB, 3 bytes a pixel, rows
	// top to bottom; grey sends it in grey. Called while transmitting, after
	// tx_init(): the modem sends it at its next chance, then goes on with the
	// text. False: this modem sends no pictures, or not this one (its size).
	virtual bool send_picture(const unsigned char *rgb, int w, int h, bool grey) { return false; }
	// Would send_picture() take a picture of this size in this mode? Asks,
	// stages nothing: a host checks a picture before the transmission it
	// waits for has begun.
	virtual bool accepts_picture(int w, int h) const { return false; }

	// ---- tuning ----------------------------------------------------------
	virtual void   set_freq(double audio_hz) = 0;         // the host sets the carrier
	virtual int    get_freq() const = 0;                  // where the modem is now (AFC moves it)
	virtual double get_txfreq_woffset() const = 0;        // the tone it transmits for that carrier
	virtual void   set_reverse(bool on) = 0;
	virtual bool   get_reverse() const = 0;
	// The next signal below or above the carrier: the modem moves onto it
	// (PSK, RTTY, SCAMP; others stay where they are). fldigi: the waterfall's
	// wheel in search mode, the <SRCHUP>/<SRCHDN> macros.
	virtual void   searchDown() = 0;
	virtual void   searchUp() = 0;
	// Look for a signal near the carrier just set and move onto it (PSK:
	// within SearchRange, at ACQsn or better), as fldigi did after a click on
	// the waterfall without Shift (set_sigsearch).
	virtual void   snap_to_signal() = 0;

	// ---- what it is ------------------------------------------------------
	virtual trx_mode get_mode() const = 0;
	virtual int      get_samplerate() const = 0;
	virtual double   get_bandwidth() const = 0;
	virtual unsigned get_cap() const = 0;                 // CAP_ bits
	enum { CAP_AFC = 1 << 0, CAP_AFC_SR = 1 << 1, CAP_REV = 1 << 2,
	       CAP_IMG = 1 << 3, CAP_BW = 1 << 4, CAP_RX = 1 << 5,
	       CAP_TX = 1 << 6
	};
};

} // namespace simpledigi
#endif
