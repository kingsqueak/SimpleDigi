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
#include "rtty_framer.h"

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
// SimpleDigi, with a host that measures the noise (view_rtty.cxx, opens,
// Metric): a station is looked for in the last VRTTY_SEARCH_S seconds of the
// spectrum and held while it is there over VRTTY_HOLD_S; its characters are
// shown while its tones have been there over the last VRTTY_TAIL_S too, at
// VRTTY_TAIL of their level over VRTTY_HOLD_S or more.
#define VRTTY_SEARCH_S 2.0
#define VRTTY_HOLD_S 2.0
#define VRTTY_TAIL_S 0.5
#define VRTTY_TAIL 0.4
// Each tone so many standard deviations over the noise, to open a channel
// and to hold it.
#define VRTTY_ZOPEN 4.0
#define VRTTY_ZHOLD 2.0
// Between the tones no more than VRTTY_MID (to open) or VRTTY_MIDHOLD (to
// hold) of the weaker tone, and VRTTY_ZMID standard deviations.
#define VRTTY_MID 0.12
#define VRTTY_MIDHOLD 0.14
#define VRTTY_ZMID 3.0
// A station is still arriving while its tones over the last VRTTY_TAIL_S
// are more than this times their level over VRTTY_SEARCH_S.
#define VRTTY_ARRIVING 3.0
// Keyed: the mark and space filters' powers, over at least VRTTY_KEYMIN
// seconds, must be correlated by less than VRTTY_KEYED times what an RTTY
// station of that S/N gives, and less than VRTTY_KEYFLOOR (keyed()).
#define VRTTY_KEYED 0.45
#define VRTTY_KEYFLOOR -0.15
#define VRTTY_KEYMIN 1.0
// The powers are taken less their own mean over about VRTTY_KEYMEAN_S
// seconds: fading moves both tones up and down together, which looks like
// the two going the same way (key_add).
#define VRTTY_KEYMEAN_S 0.25
// Steady: the bits, over the middle half of each, agree with their middle
// by at least 1 - VRTTY_EYE / x (x as in keyed()), between VRTTY_EYEFLOOR
// and VRTTY_EYECAP, over VRTTY_EYEMIN frames' weight and more (steady()).
#define VRTTY_EYE 0.4
#define VRTTY_EYECAP 0.95
#define VRTTY_EYEFLOOR 0.8
#define VRTTY_EYEMIN 1.5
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

	// SimpleDigi: with a host that measures the noise (Spectrum::band_snr).
	// The tones' S/N over the last VRTTY_HOLD_S seconds and VRTTY_TAIL_S,
	// worked out once a measurement (metric_at: the one they are of).
	long		metric_at;
	double		tone_short;		// both tones' S/N, their mean, over the last VRTTY_TAIL_S
	bool		tones;			// both tones are there (long): AFC
	bool		hold;			// and little between them: the station is there
	bool		gate;			// and still there (short): its characters are shown
	bool		held_once;		// hold has been true since the channel opened
	double		opened_at;		// where it opened
	// The power out of the mark and the space filter, every half symbol:
	// their means, mean squares and mean product, over the last kn of them
	// (up to about VRTTY_HOLD_S). One tone is on at a time in RTTY, so the
	// two go opposite ways (keyed).
	double		km, ks, kmm, kss, kms;
	int			kn, kcnt;
	double		kem, kes;		// each power's mean over VRTTY_KEYMEAN_S
	int			ken;
	// How steady the bit is over the middle half of each bit of a frame
	// (start bit to stop bit): the share of it that agrees with the middle,
	// a frame's mean decaying by 0.8 a frame (eyes: their count, likewise);
	// frame_eye, frame_bits: the frame being read.
	double		eye, eyes, frame_eye;
	int			frame_bits;
	// SimpleDigi: the decoder's whole-frame receiver (cfg.rtty_framing,
	// rtty_framer.h) reads the characters; fldigi's (rx) still runs for
	// how steady the bits are (steady()). prev_zmark, prev_zspace: the
	// filters' last output, for the AFC.
	RttyFramer	framer;
	cmplx		prev_zmark, prev_zspace;
};

// SimpleDigi: what band_snr() says of an RTTY station centred somewhere.
struct Tones {
	double lo, hi;		// each tone: S/N in a band one baud wide
	double sigma;		// their spread on noise alone
	double mid;			// between the tones, where an RTTY signal has little
	double sigma_mid;	// its spread; 0: too narrow a gap to measure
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
	bool rx(int ch, bool bit, bool show);
	bool show_char(int ch);
	void framer_reset(int ch);

	int rttyxprocess();
	char baudot_dec(int ch, unsigned char data);
	void Metric(int ch);
	void fldigi_metric(int ch);
	void count_down(int ch);
	void fldigi_find_signals();
	bool tones(double f, double span_s, Tones &t) const;
	bool opens(const Tones &t) const;
	bool opens_at(double f) const;
	double centre(double f) const;
	bool taken(int ch, double f) const;
	double fine(double f) const;
	void key_reset(int ch);
	void key_add(int ch, double m, double s);
	double keying(int ch) const;
	bool keyed(int ch, double tone) const;
	bool steady(int ch, double tone) const;
	double squelch() const;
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
	void look(int ch);

};

//extern view_rtty *rttyviewer;

#endif
