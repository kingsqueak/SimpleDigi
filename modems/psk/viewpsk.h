// ----------------------------------------------------------------------------
// viewpsk.h  --  psk modem
//
// Copyright (C) 2008
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.
//
// Fldigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with fldigi.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

#ifndef _VIEWPSK_H
#define _VIEWPSK_H

#include <ctime>

#include "complex.h"
#include "modem_base.h"
#include "globals.h"
#include "filters.h"
#include "pskeval.h"
#include "psk_settings.h"
#include "viterbi.h"
#include "mfskvaricode.h"
#include "interleave.h"
#include "psk_coherent.h"

//=====================================================================
#define	VPSKSAMPLERATE	(8000)
#define VAFCDECAY 8
#define MAXCHANNELS 30
#define VSEARCHWIDTH 70
#define VSIGSEARCH 5
#define VWAITCOUNT 4
#define NULLFREQ 1e6
// The audio comes in blocks of this many samples (fldigi: WF_BLOCKSIZE);
// the time-outs are counted in blocks.
#define VPSK_BLOCKSIZE 512
// With a browser that keeps text, a channel searches again this many
// seconds after its signal has gone (fldigi-qt: VDECODEHOLD).
#define VPSK_DECODEHOLD 15
// SimpleDigi: the envelope test of the DCD (viewpsk::envelope). Measured on
// BPSK31 against six other modes and a carrier: from -12 dB S/N the station's
// swing is mostly over 0.02, theirs mostly under it. Opening the DCD takes
// VENVON; holding it, VENVMIN. For PSK31; the faster modes average over as
// many seconds and come down by the fourth root of their speed
// (viewpsk::envdecay, envthreshold).
#define VENVDECAY 64		// symbols of PSK31
#define VENVMIN 0.02
#define VENVON 0.035
// SimpleDigi: the DCD's quality is averaged over this many PSK31 symbols
// (four times as many for QPSK31, ten for PSK125R, and as many seconds in
// the faster modes; viewpsk::sqldecay), not fldigi's
// SQLDECAY, and its threshold lowered in step, so that noise opens it no
// more often than before. 35 against 20 and 50, tests/psk_scan_check.py.
#define VDCDDECAY 35
// SimpleDigi: once open, the DCD holds while the quality stays over this
// share of the threshold that opened it (near the noise it dipped under,
// and the text was lost).
#define VDCDHOLD 0.5
// QPSK's quality is its phase steps times four, and near the noise it
// swings further under its average than BPSK's: QPSK31 at -12 dB read
// 53-64% of its text holding at half, 69-83% at a quarter (the decoder
// 83-89%), with no more rows of noise or of other modes.
#define VQPSKHOLD 0.25
// SimpleDigi: QPSK's DCD also opens on its code. Every symbol of a QPSK
// station passes a parity check of its convolutional code (the syndrome:
// stream one through the second polynomial plus stream two through the
// first is zero); noise and other modes pass it half the time. Averaged as
// +1/-1 over sqldecay() symbols it is 0 for them, with a spread of about
// 1/sqrt(sqldecay()); a QPSK31 station 14 dB under the noise in 2.5 kHz
// stands at 0.13, where the phase steps' quality is a fifth of its
// threshold. Opening takes VQSYND/sqrt(sqldecay()) (0.12 in QPSK31) at the
// squelch as it comes, holding half that.
#define VQSYND 1.42
#define VQSYNDHOLD 0.5
#define VENVWARM 16			// symbols before it counts
#define VQPSK_SOFT_SCALE 100.0	// as psk.cxx's QPSK_SOFT_SCALE
//=====================================================================

struct CHANNEL {
	double			phaseacc;
	cmplx			prevsymbol;
	cmplx			quality;
	unsigned int	shreg;
	unsigned int	shreg2;
	double			metric;

	double			frequency;
	double			freqerr;
	double			phase;
	double			syncbuf[16];
	double			env[16];		// SimpleDigi: the envelope over a symbol, slowly averaged (envelope())
	double			envdepth;		// its swing at the symbol rate, against its mean
	int				nsym;			// symbols since the channel took its frequency
	double			dmag_avg;		// SimpleDigi: QPSK soft decisions (qpsk_softsymbols)
	unsigned char	qsoft[2];
	// SimpleDigi: the QPSK code's parity check (rx_qpsk): the last five
	// hard decisions of each of its two bit streams, and how much more often
	// than not they have passed it.
	unsigned		h1, h2;
	double			synd;
	double			averageamp;
	// SimpleDigi: BPSK and PSK-R read against the station's carrier, as the
	// decoder (cfg.PSKcoherent; psk_coherent.h). The AFC keeps the bits of
	// the symbol-to-symbol phase (afcbits).
	psk_coherent	coh;
	psk_tuning_history tune;
	int				afcbits;

	C_FIR_filter	*fir1;
	C_FIR_filter	*fir2;
	viterbi 		*dec;
	viterbi			*dec2;

	unsigned int 	bitshreg;
	int 			rxbitstate;

	unsigned char	symbolpair[2];
	int				fecmet;
	int				fecmet2;

	interleave		*Rxinlv;
	interleave		*Rxinlv2;

	int				bits;
	double 			bitclk;
	unsigned int	dcdshreg;
	unsigned int	dcdshreg2;
	int 			dcd;
	int				waitcount;
	int				timeout;
	bool			reset;
	int				acquire;
	// Text stays on screen this long after the last signal.
	int				textage;
	// Released to search again, with the last station's text still shown.
	bool			held;
	double			textfreq;

};

// Modernised (docs/MODERNISING.md): the scanner inside one psk modem. It is
// handed that modem's settings, its event sink and the modem itself (for
// its reverse), and uses no global.
class viewpsk {

private:
	const PskSettings &cfg;
	const simpledigi::BaseSettings &base;
	simpledigi::EventSink *events;
	const simpledigi::Modem *owner;

	// fldigi's UI hooks of these names, to the event sink
	void		viewaddchr(int ch, int freq, char c) { if (events) events->channel_char(ch, freq, c); }
	void		viewclearchannel(int ch) { if (events) events->channel_clear(ch); }

	trx_mode	viewmode;

	int			symbollen;
	int			symbits;
	double		bandwidth;
	int			dcdbits;

	int			fa;
	int			fb;
	int			ftest;
	double		test_peak_amp;
	time_t		now;
	bool		reset_all;
	bool		tracked;
	bool		browser_changed;

	CHANNEL		channel[MAXCHANNELS];
	int			nchannels;
	int			lowfreq;

	bool		_pskr;
	bool		_qpsk;

	pskeval*	evalpsk;

	void		rx_symbol(int ch, cmplx symbol);
	void 		rx_bit(int ch, int bit);
	void		findsignal(int);
	void		afc(int);

	void 		rx_bit2(int ch, int bit);
	void		rx_pskr(int ch, unsigned char symbol);
	void		rx_qpsk(int ch, int bits);

	bool		is_valid_char(int &c);

	inline void		timeout_check();
	void		drop(int ch, bool keep);
	void		envelope(int ch, int steps);
	void		qpsk_softsymbols(int ch, cmplx d);
	int			sqldecay() const;
	int			envdecay() const;
	double		envthreshold() const;
	int			dup_loser(int lo, int hi, bool same) const;
	void		hold(int ch);
	void		clear_text(int ch);
	inline void		insert();

public:
	viewpsk(pskeval* eval, trx_mode mode, const PskSettings &psk_settings,
			const simpledigi::BaseSettings &base_settings,
			simpledigi::EventSink *event_sink, const simpledigi::Modem *owning_modem);
	~viewpsk();
	void init();
	void restart(trx_mode mode);
	void rx_init() {};
	void tx_init() {};
	void restart() {};
	int rx_process(const double *buf, int len);
	int get_freq(int n);
	void set_freq(int n, double f) { channel[n].frequency = f; }
	void findsignals();
	void clearch(int n);
	void clear();

};

#endif
