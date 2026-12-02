// ----------------------------------------------------------------------------
// rtty.h  --  RTTY modem
//
// Copyright (C) 2006
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code
// distribution.
//  gmfsk Copyright (C) 2001, 2002, 2003
//  Tomi Manninen (oh2bns@sral.fi)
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

#ifndef VIEW_RTTY_H
#define VIEW_RTTY_H

//#include "rtty.h"
#include "complex.h"
#include "modem_base.h"
#include "globals.h"
#include "filters.h"
#include "fftfilt.h"
#include "rtty_settings.h"

#define	VIEW_RTTY_SampleRate	8000

#define VIEW_MAXPIPE 1024
#define	VIEW_RTTY_MAXBITS	(2 * VIEW_RTTY_SampleRate / 23 + 1)

#define MAX_CHANNELS 30
// The audio comes in blocks of this many samples (fldigi: WF_BLOCKSIZE);
// the time-outs are counted in blocks.
#define VRTTY_BLOCKSIZE 512
// With a browser that keeps text, a channel searches again this many
// seconds after its signal has gone (fldigi-qt: VDECODEHOLD).
#define VRTTY_DECODEHOLD 15
#ifndef NULLFREQ
#define NULLFREQ 1e6
#endif

// Modernised (docs/MODERNISING.md): the scanner inside one rtty modem. It
// is handed that modem's settings, its spectrum service, its event sink and
// the modem itself (for its reverse), and uses no global. fldigi made it a
// modem of its own; it never was one to a host.
class view_rtty {
public:
enum CHANNEL_STATE {IDLE, SRCHG, RCVNG, WAITING};
enum RTTY_RX_STATE {
	RTTY_RX_STATE_IDLE = 0,
	RTTY_RX_STATE_START,
	RTTY_RX_STATE_DATA,
	RTTY_RX_STATE_PARITY,
	RTTY_RX_STATE_STOP,
	RTTY_RX_STATE_STOP2
};
enum RTTY_PARITY {
	RTTY_PARITY_NONE = 0,
	RTTY_PARITY_EVEN,
	RTTY_PARITY_ODD,
	RTTY_PARITY_ZERO,
	RTTY_PARITY_ONE
};

	static const double	SHIFT[];
	static const double	BAUD[];
	static const int		BITS[];
	static const int		FILTLEN[];
	static const int		numshifts;
	static const int		numbauds;
	int		filter_length;

private:

struct RTTY_CHANNEL {

	int				state;

	double			phaseacc;

	fftfilt *mark_filt;
	fftfilt *space_filt;

	Cmovavg		*bits;
	bool		nubit;
	bool		bit;

	bool		bit_buf[VIEW_RTTY_MAXBITS];

	double mark_phase;
	double space_phase;

	double		metric;

	int			rxmode;
	RTTY_RX_STATE	rxstate;

	double		frequency;
	double		freqerr;
	double		phase;
	double		posfreq;
	double		negfreq;
	double		freqerrhi;
	double		freqerrlo;
	double		poserr;
	double		negerr;
	int			poscnt;
	int			negcnt;
	int			timeout;
	// Text stays on screen this long after the last signal.
	int			textage;
	// Released to search again, with the last station's text still shown.
	bool		held;
	double		textfreq;

	double		mark_mag;
	double		space_mag;
	double		mark_env;
	double		space_env;
	double		noise_floor;
	double		mark_noise;
	double		space_noise;

	double		sigpwr;
	double		noisepwr;
	double		avgsig;

	double		prevsymbol;
	cmplx		prevsmpl;
	int			counter;
	int			bitcntr;
	int			rxdata;
	int			inp_ptr;

	cmplx		mark_history[VIEW_MAXPIPE];
	cmplx		space_history[VIEW_MAXPIPE];

	int			sigsearch;
};

	const RttySettings &cfg;
	const simpledigi::BaseSettings &base;
	simpledigi::Spectrum *spectrum;
	simpledigi::EventSink *events;
	const simpledigi::Modem *owner;

	// fldigi's UI hooks of these names, to the event sink
	void		viewaddchr(int ch, int freq, char c) { if (events) events->channel_char(ch, freq, c); }
	void		viewclearchannel(int ch) { if (events) events->channel_clear(ch); }

	// what fldigi's modem base class gave it
	trx_mode	mode;
	int			samplerate;
	bool		reverse;
	double		bandwidth;
	const char	*figures;		// the figures case in use (fldigi: a file static)
	bool		rx_bit;			// rx_process (fldigi: a function static)

	double shift;
	int symbollen;
	int nbits;
	int stoplen;
	int msb;
	bool useFSK;

	RTTY_CHANNEL	channel[MAX_CHANNELS];

	double		rtty_squelch;
	double		rtty_shift;
	double      rtty_BW;
	double		rtty_baud;
	int 		rtty_bits;
	RTTY_PARITY	rtty_parity;
	int			rtty_stop;
	bool		rtty_msbfirst;

	int bflen;
	double bp_filt_lo;
	double bp_filt_hi;

	int txmode;
	int preamble;

	void clear_syncscope();
	void update_syncscope();
	cmplx mixer(double &phase, double f, cmplx in);

	unsigned char bitreverse(unsigned char in, int n);
	int decode_char(int ch);
	int rttyparity(unsigned int);
	bool rx(int ch, bool bit);

	int rttyxprocess();
	char baudot_dec(int ch, unsigned char data);
	void Metric(int ch);
	int decode_hold();
	int text_hold();
	void reset_channel(int ch);
	void clear_text(int ch);
public:
	view_rtty(trx_mode mode, const RttySettings &rtty_settings,
			  const simpledigi::BaseSettings &base_settings, simpledigi::Spectrum *spectrum,
			  simpledigi::EventSink *event_sink, const simpledigi::Modem *owning_modem);
	~view_rtty();
	void init();
	void rx_init();
	void tx_init() {}
	// filter_bw: the receive filter's bandwidth, which the modem works out
	// (fldigi: the setting RTTY_BW, which the modem wrote)
	void restart(double filter_bw);
	void reset_filters(int ch);
	int rx_process(const double *buf, int len);
	int tx_process();

	void find_signals();
	void clearch(int ch);
	void clear();
	int get_freq(int n) { return (int)channel[n].frequency;}

	bool is_mark_space(int ch, int &);
	bool is_mark(int ch);

};

//extern view_rtty *rttyviewer;

#endif
