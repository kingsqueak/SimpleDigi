// ----------------------------------------------------------------------------
// rtty.cxx  --  RTTY modem
//
// Copyright (C) 2006-2010
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code
// distribution.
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

#include <config.h>
#include <iostream>

//#include "rtty.h"
#include <stdlib.h>
#include <math.h>

#include "rtty.h"		// LETTERS, FIGURES; and view_rtty.h
#include "misc.h"

//=====================================================================
// Baudot support
//=====================================================================

static const char letters[32] = {
	'\0',	'E',	'\n',	'A',	' ',	'S',	'I',	'U',
	'\r',	'D',	'R',	'J',	'N',	'F',	'C',	'K',
	'T',	'Z',	'L',	'W',	'H',	'Y',	'P',	'Q',
	'O',	'B',	'G',	' ',	'M',	'X',	'V',	' '
};

/*
 * U.S. version of the figures case.
 */
static const char USTTY_figures[32] = {
	'\0',	'3',	'\n',	'-',	' ',	'\a',	'8',	'7',
	'\r',	'$',	'4',	'\'',	',',	'!',	':',	'(',
	'5',	'"',	')',	'2',	'#',	'6',	'0',	'1',
	'9',	'?',	'&',	' ',	'.',	'/',	';',	' '
};

/*
 * ITA-2 version of the figures case
 */
static const char ITA2_figures[32] = {
	'\0',	'3',	'\n',	'-',	' ',	'\'',	'8',	'7',
	'\r',	' ',	'4',	'\a',	',',	'!',	':',	'(',
	'5',	'+',	')',	'2',	'#',	'6',	'0',	'1',
	'9',	'?',	'&',	' ',	'.',	'/',	'=',	' '
};


const double	view_rtty::SHIFT[] = {23, 85, 160, 170, 182, 200, 240, 350, 425, 850};
// FILTLEN must be same size as BAUD
const double	view_rtty::BAUD[]  = {45, 45.45, 50, 56, 75, 100, 110, 150, 200, 300};
const int		view_rtty::FILTLEN[] = { 512, 512, 512, 512, 512, 512, 512, 256, 128, 64};
const int		view_rtty::BITS[]  = {5, 7, 8};
const int		view_rtty::numshifts = (int)(sizeof(SHIFT) / sizeof(*SHIFT));
const int		view_rtty::numbauds = (int)(sizeof(BAUD) / sizeof(*BAUD));

void view_rtty::rx_init()
{
	// Every channel, not only the VIEWERchannels there were at the start: the
	// setting can be raised later, and those channels must not start with
	// whatever was in memory.
	for (int ch = 0; ch < MAX_CHANNELS; ch++) {
		channel[ch].state = IDLE;
		channel[ch].rxstate = RTTY_RX_STATE_IDLE;
		channel[ch].rxmode = LETTERS;
		channel[ch].phaseacc = 0;
		channel[ch].timeout = 0;
		channel[ch].textage = 0;
		channel[ch].held = false;
		channel[ch].textfreq = NULLFREQ;
		channel[ch].frequency = NULLFREQ;
		channel[ch].poserr = channel[ch].negerr = 0.0;

		channel[ch].mark_phase = 0;
		channel[ch].space_phase = 0;
		channel[ch].mark_mag = 0;
		channel[ch].space_mag = 0;
		channel[ch].mark_env = 0;
		channel[ch].space_env = 0;

		channel[ch].inp_ptr = 0;
		channel[ch].metric_at = -1;
		channel[ch].tone_short = 0;
		channel[ch].tones = channel[ch].hold = channel[ch].gate = false;
		channel[ch].held_once = false;
		channel[ch].opened_at = NULLFREQ;
		key_reset(ch);
		framer_reset(ch);

		for (int i = 0; i < VIEW_MAXPIPE; i++)
			channel[ch].mark_history[i] =
			channel[ch].space_history[i] = cmplx(0,0);
	}
}

void view_rtty::init()
{
	reverse = owner->get_reverse();		// fldigi: the waterfall's Reverse() and USB()
	rx_init();
}

view_rtty::~view_rtty()
{
	for (int ch = 0; ch < MAX_CHANNELS; ch ++) {
		if (channel[ch].mark_filt) delete channel[ch].mark_filt;
		if (channel[ch].space_filt) delete channel[ch].space_filt;
		if (channel[ch].bits) delete channel[ch].bits;
	}
}

void view_rtty::reset_filters(int ch)
{
	delete channel[ch].mark_filt;
	channel[ch].mark_filt = new fftfilt(rtty_baud/samplerate, filter_length);
	channel[ch].mark_filt->rtty_filter(rtty_baud/samplerate);
	delete channel[ch].space_filt;
	channel[ch].space_filt = new fftfilt(rtty_baud/samplerate, filter_length);
	channel[ch].space_filt->rtty_filter(rtty_baud/samplerate);
}

void view_rtty::restart(double filter_bw)
{
	double stl;

	rtty_shift = shift = (cfg.rtty_shift < numshifts ?
			      SHIFT[cfg.rtty_shift] : cfg.rtty_custom_shift);
	rtty_baud = BAUD[cfg.rtty_baud];
	filter_length = FILTLEN[cfg.rtty_baud];

	nbits = rtty_bits = BITS[cfg.rtty_bits];
	if (rtty_bits == 5)
		rtty_parity = RTTY_PARITY_NONE;
	else
		switch (cfg.rtty_parity) {
			case 0 : rtty_parity = RTTY_PARITY_NONE; break;
			case 1 : rtty_parity = RTTY_PARITY_EVEN; break;
			case 2 : rtty_parity = RTTY_PARITY_ODD; break;
			case 3 : rtty_parity = RTTY_PARITY_ZERO; break;
			case 4 : rtty_parity = RTTY_PARITY_ONE; break;
			default : rtty_parity = RTTY_PARITY_NONE; break;
		}
	rtty_stop = cfg.rtty_stop;


	symbollen = (int) (samplerate / rtty_baud + 0.5);
	bflen = symbollen/3;

	bandwidth = shift;		// fldigi: set_bandwidth(shift), of this scanner's own modem object

	rtty_BW = filter_bw;

	bp_filt_lo = (shift/2.0 - rtty_BW/2.0) / samplerate;
	if (bp_filt_lo < 0) bp_filt_lo = 0;
	bp_filt_hi = (shift/2.0 + rtty_BW/2.0) / samplerate;

// stop length = 1, 1.5 or 2 bits
	rtty_stop = cfg.rtty_stop;
	if (rtty_stop == 0) stl = 1.0;
	else if (rtty_stop == 1) stl = 1.5;
	else stl = 2.0;
	stoplen = (int) (stl * samplerate / rtty_baud + 0.5);

	for (int ch = 0; ch < MAX_CHANNELS; ch ++) {

		reset_filters(ch);
		channel[ch].framer.setup(samplerate, rtty_baud,
			nbits + (rtty_parity != RTTY_PARITY_NONE ? 1 : 0), stl);

		channel[ch].state = IDLE;
		channel[ch].timeout = 0;
		channel[ch].textage = 0;
		channel[ch].held = false;
		channel[ch].textfreq = NULLFREQ;
		channel[ch].freqerr = 0.0;
		channel[ch].metric = 0.0;
		channel[ch].sigpwr = 0.0;
		channel[ch].noisepwr = 0.0;
		channel[ch].sigsearch = 0;
		channel[ch].frequency = NULLFREQ;
		channel[ch].counter = symbollen / 2;
		channel[ch].mark_phase = 0;
		channel[ch].space_phase = 0;
		channel[ch].mark_mag = 0;
		channel[ch].space_mag = 0;
		channel[ch].mark_env = 0;
		channel[ch].space_env = 0;
		channel[ch].inp_ptr = 0;

		if (channel[ch].bits)
			channel[ch].bits->setLength(symbollen / 8);
		else
			channel[ch].bits = new Cmovavg(symbollen / 8);

		channel[ch].mark_noise = channel[ch].space_noise = 0;
		channel[ch].bit = channel[ch].nubit = true;

		for (int i = 0; i < VIEW_RTTY_MAXBITS; i++) channel[ch].bit_buf[i] = 0.0;

		for (int i = 0; i < VIEW_MAXPIPE; i++)
			channel[ch].mark_history[i] = channel[ch].space_history[i] = cmplx(0,0);
	}

	rx_init();
}

view_rtty::view_rtty(trx_mode tty_mode, const RttySettings &rtty_settings,
					 const simpledigi::BaseSettings &base_settings, simpledigi::Spectrum *spectrum_service,
					 simpledigi::EventSink *event_sink, const simpledigi::Modem *owning_modem)
	: cfg(rtty_settings), base(base_settings), spectrum(spectrum_service),
	  events(event_sink), owner(owning_modem)
{
	mode = tty_mode;

	samplerate = VIEW_RTTY_SampleRate;
	reverse = false;
	bandwidth = 0;
	figures = USTTY_figures;
	rx_bit = true;		// fldigi: static bool bit = true

	for (int ch = 0; ch < MAX_CHANNELS; ch ++) {
		channel[ch].mark_filt = (fftfilt *)0;
		channel[ch].space_filt = (fftfilt *)0;
		channel[ch].bits = (Cmovavg *)0;
		// fldigi left these for the first character to set; they started as
		// whatever the heap held, zeros in a process that has just started
		channel[ch].rxdata = channel[ch].bitcntr = 0;
		channel[ch].noise_floor = 0;
		channel[ch].phase = channel[ch].posfreq = channel[ch].negfreq = 0;
		channel[ch].freqerrhi = channel[ch].freqerrlo = 0;
		channel[ch].poscnt = channel[ch].negcnt = 0;
		channel[ch].avgsig = channel[ch].prevsymbol = 0;
		channel[ch].prevsmpl = cmplx(0, 0);
	}

	// fldigi read the setting RTTY_BW here, at its stored value; the modem
	// restarts this at once with its own. It sets nothing that is used.
	restart(68.0);
}

cmplx view_rtty::mixer(double &phase, double f, cmplx in)
{
	cmplx z = cmplx( cos(phase), sin(phase)) * in;;

	phase -= TWOPI * f / samplerate;
	if (phase < - TWOPI) phase += TWOPI;

	return z;
}


unsigned char view_rtty::bitreverse(unsigned char in, int n)
{
	unsigned char out = 0;

	for (int i = 0; i < n; i++)
		out = (out << 1) | ((in >> i) & 1);

	return out;
}

static int rparity(int c)
{
	int w = c;
	int p = 0;
	while (w) {
		p += (w & 1);
		w >>= 1;
	}
	return p & 1;
}

int view_rtty::rttyparity(unsigned int c)
{
	c &= (1 << nbits) - 1;

	switch (rtty_parity) {
	default:
	case RTTY_PARITY_NONE:
		return 0;

	case RTTY_PARITY_ODD:
		return rparity(c);

	case RTTY_PARITY_EVEN:
		return !rparity(c);

	case RTTY_PARITY_ZERO:
		return 0;

	case RTTY_PARITY_ONE:
		return 1;
	}
}

int view_rtty::decode_char(int ch)
{
	unsigned int parbit, par, data;

	parbit = (channel[ch].rxdata >> nbits) & 1;
	par = rttyparity(channel[ch].rxdata);

	if (rtty_parity != RTTY_PARITY_NONE && parbit != par)
		return 0;

	data = channel[ch].rxdata & ((1 << nbits) - 1);

	if (nbits == 5)
		return baudot_dec(ch & 0x7F, data);

	return data;
}

bool view_rtty::is_mark_space( int ch, int &correction)
{
	correction = 0;
// test for rough bit position
	if (channel[ch].bit_buf[0] && !channel[ch].bit_buf[symbollen-1]) {
// test for mark/space straddle point
		for (int i = 0; i < symbollen; i++)
			correction += channel[ch].bit_buf[i];
		if (abs(symbollen/2 - correction) < 6) // too small & bad signals are not decoded
			return true;
	}
	return false;
}

bool view_rtty::is_mark(int ch)
{
	return channel[ch].bit_buf[symbollen / 2];
}

// SimpleDigi: how steady the bit about to be read is over the middle half
// of it (steady()), added to the frame's.
void view_rtty::look(int ch)
{
	RTTY_CHANNEL &c = channel[ch];
	const bool mid = c.bit_buf[symbollen / 2];
	int same = 0, n = 0;
	for (int i = symbollen / 4; i < 3 * symbollen / 4; i++, n++)
		same += c.bit_buf[i] == mid;
	c.frame_eye += (double)same / n;
	c.frame_bits++;
}

// show: fldigi's receiver prints its characters (false: the whole-frame
// receiver does, and this one only measures how steady the bits are)
bool view_rtty::rx(int ch, bool bit, bool show)
{
	bool flag = false;

	int correction = 0;

	for (int i = 1; i < symbollen; i++)
		channel[ch].bit_buf[i-1] = channel[ch].bit_buf[i];
	channel[ch].bit_buf[symbollen - 1] = bit;

	switch (channel[ch].rxstate) {
	case RTTY_RX_STATE_IDLE:
		if ( is_mark_space(ch, correction)) {
			channel[ch].rxstate = RTTY_RX_STATE_START;
			channel[ch].counter = correction;
		}
		break;
	case RTTY_RX_STATE_START:
		if (--channel[ch].counter == 0) {
			channel[ch].frame_eye = 0;
			channel[ch].frame_bits = 0;
			look(ch);
			if (!is_mark(ch)) {
				channel[ch].rxstate = RTTY_RX_STATE_DATA;
				channel[ch].counter = symbollen;
				channel[ch].bitcntr = 0;
				channel[ch].rxdata = 0;
			} else {
				channel[ch].rxstate = RTTY_RX_STATE_IDLE;
			}
		}
		break;
	case RTTY_RX_STATE_DATA:
		if (--channel[ch].counter == 0) {
			look(ch);
			channel[ch].rxdata |= is_mark(ch) << channel[ch].bitcntr++;
			channel[ch].counter = symbollen;
		}
		if (channel[ch].bitcntr == nbits + (rtty_parity != RTTY_PARITY_NONE ? 1 : 0))
			channel[ch].rxstate = RTTY_RX_STATE_STOP;
		break;
	case RTTY_RX_STATE_STOP:
		if (--channel[ch].counter == 0) {
			look(ch);
			channel[ch].eye = channel[ch].eye * 0.8 + channel[ch].frame_eye / channel[ch].frame_bits;
			channel[ch].eyes = channel[ch].eyes * 0.8 + 1;
			if (is_mark(ch)) {
				if (show) show_char(ch);
				flag = true;
			}
			channel[ch].rxstate = RTTY_RX_STATE_IDLE;
		}
		break;
	default : break;
	}

	return flag;
}

// The character in rxdata, shown in the channel's row if its station is
// there (the gate) or, with a host that does not measure the noise, over the
// squelch. True when shown.
bool view_rtty::show_char(int ch)
{
	if (!(spectrum && spectrum->measures_noise() ? channel[ch].gate : channel[ch].metric > rtty_squelch))
		return false;
	unsigned char c = decode_char(ch);
// print this RTTY_CHANNEL
	if ( c != 0 ) {
		// A different station in this slot replaces the text kept
		// from the last one. The same station keeps its QSO.
		if (channel[ch].held) {
			if (fabs(channel[ch].textfreq - channel[ch].frequency) > rtty_baud)
				viewclearchannel(ch);
			channel[ch].held = false;
			channel[ch].textfreq = NULLFREQ;
		}
		viewaddchr(ch, (int)channel[ch].frequency, c);
	}
	return true;
}

void view_rtty::framer_reset(int ch)
{
	channel[ch].framer.reset();
	channel[ch].prev_zmark = channel[ch].prev_zspace = cmplx(0, 0);
}

// SimpleDigi: the S/N of a station centred at f, from the host's measure of
// the noise (Spectrum::band_snr): each tone in a band one baud wide, and the
// gap between them, over the last span_s seconds. False: the host has no
// figure for the noise yet.
bool view_rtty::tones(double f, double span_s, Tones &t) const
{
	double s1, s2;
	if (!spectrum->band_snr(f - shift / 2, rtty_baud, span_s, t.lo, s1) ||
		!spectrum->band_snr(f + shift / 2, rtty_baud, span_s, t.hi, s2))
		return false;
	t.sigma = std::max(s1, s2);
	// The gap less a baud at each side, where an RTTY signal's tones have
	// little of their power: a wide signal of another mode (MFSK, Olivia,
	// THOR, DominoEX) has as much there as anywhere.
	const double gap = shift - 2 * rtty_baud;
	t.mid = 0;
	t.sigma_mid = 0;
	if (gap >= rtty_baud && !spectrum->band_snr(f, gap, span_s, t.mid, t.sigma_mid))
		t.sigma_mid = 0;
	return true;
}

// The power at the weaker tone of a station centred at f, in the fine
// spectrum: the weaker, so that a strong neighbour's tone in one of them
// does not draw a channel off a weak station.
double view_rtty::fine(double f) const
{
	return std::min(spectrum->power_density(f - shift / 2, rtty_baud),
		spectrum->power_density(f + shift / 2, rtty_baud));
}

// Where, within a baud of f, the fine spectrum has most power at both tones
// (band_snr's bins are 15.6 Hz apart, and a station near the edge of a
// channel's slot was taken from the next slot a baud off).
double view_rtty::centre(double f) const
{
	double best = f, bestp = -1;
	for (double g = f - rtty_baud; g <= f + rtty_baud; g += 1) {
		if (g - shift / 2 - rtty_baud < 1) continue;
		double p = fine(g);
		if (p > bestp) { bestp = p; best = g; }
	}
	return best;
}

// Is there a station at f that a channel other than ch has?
bool view_rtty::taken(int ch, double f) const
{
	for (int k = 0; k < cfg.VIEWERchannels; k++)
		if (k != ch && channel[k].state != IDLE && fabs(channel[k].frequency - f) < 2 * rtty_baud)
			return true;
	return false;
}

// The squelch: the least S/N of either tone (in a band a baud wide) for a
// station to be listed.
double view_rtty::squelch() const
{
	return pow(10, cfg.VIEWER_rttysquelch / 10.0);
}

// Is there a station at f, and has it been there a while? One that has only
// just come waits until it fills more of the search's span: its first
// moments (the mark tone alone, often) put the channel a baud off, where
// nothing decodes and so nothing pulls it in.
bool view_rtty::opens_at(double f) const
{
	Tones t, u;
	if (!tones(f, VRTTY_SEARCH_S, t) || !opens(t)) return false;
	return tones(f, VRTTY_TAIL_S, u) && u.lo + u.hi <= VRTTY_ARRIVING * (t.lo + t.hi);
}

// Does a station open a channel? Both tones over the squelch, and so far
// over the noise that noise alone hardly ever reads as much (VRTTY_ZOPEN
// standard deviations, each: noise in the whole band, five minutes of it,
// never did); little between them.
bool view_rtty::opens(const Tones &t) const
{
	const double weak = std::min(t.lo, t.hi);
	if (weak < squelch() || weak < VRTTY_ZOPEN * t.sigma) return false;
	if (t.sigma_mid > 0 && t.mid > VRTTY_MID * weak + VRTTY_ZMID * t.sigma_mid) return false;
	return true;
}

void view_rtty::key_reset(int ch)
{
	RTTY_CHANNEL &c = channel[ch];
	c.km = c.ks = c.kmm = c.kss = c.kms = 0;
	c.kn = c.kcnt = 0;
	c.kem = c.kes = 0;
	c.ken = 0;
	c.eye = c.eyes = c.frame_eye = 0;
	c.frame_bits = 0;
}

void view_rtty::key_add(int ch, double m, double s)
{
	RTTY_CHANNEL &c = channel[ch];
	if (++c.kcnt < symbollen / 2) return;
	c.kcnt = 0;
	// Each power less its recent mean: a fading station's two tones rise
	// and fall together over a second or so, and on the raw powers that
	// took the correlation from about -0.6 to -0.25 at +20 dB (moderate
	// fading), so the gate stayed shut through half of its text. Keying
	// alternates the tones every bit or few; the fading is far slower.
	const int nmean = std::max(2, (int)(VRTTY_KEYMEAN_S * rtty_baud * 2));
	if (c.ken < nmean) c.ken++;
	c.kem = decayavg(c.kem, m, c.ken);
	c.kes = decayavg(c.kes, s, c.ken);
	m -= c.kem;
	s -= c.kes;
	const int most = (int)(VRTTY_HOLD_S * rtty_baud * 2);
	if (c.kn < most) c.kn++;
	c.km = decayavg(c.km, m, c.kn);
	c.ks = decayavg(c.ks, s, c.kn);
	c.kmm = decayavg(c.kmm, m * m, c.kn);
	c.kss = decayavg(c.kss, s * s, c.kn);
	c.kms = decayavg(c.kms, m * s, c.kn);
}

// How the mark and space filters' powers go together: -1 for an RTTY
// station well over the noise (one tone or the other), 0 for noise and for
// two steady signals (a carrier beside a PSK station), a little under 0 for
// one of many tones (MFSK, Olivia). 0 until there are VRTTY_KEYMIN seconds.
double view_rtty::keying(int ch) const
{
	const RTTY_CHANNEL &c = channel[ch];
	if (c.kn < VRTTY_KEYMIN * rtty_baud * 2) return 0;
	const double vm = c.kmm - c.km * c.km, vs = c.kss - c.ks * c.ks;
	if (!(vm > 0 && vs > 0)) return 0;
	return (c.kms - c.km * c.ks) / sqrt(vm * vs);
}

// Is the channel's signal keyed as RTTY is, one tone or the other? tone:
// the tones' S/N in a band a baud wide (band_snr). For an RTTY station
// whose tone, when on, is x times the noise out of its filter, the noise
// takes the correlation from -1 to -(x / (x + 2))^2; x is about 2.1 times
// that S/N (a tone is on half the time, and the filter takes 1.4 baud of
// noise). Measured: -0.30 at 12 dB under the noise in 2500 Hz, -0.49 at
// 9 dB under. Another mode's tones are one of many: MFSK16 or DominoEX
// gives about -0.3 however strong, Olivia less; two steady signals (a
// carrier beside a PSK station) 0.
bool view_rtty::keyed(int ch, double tone) const
{
	const double x = 2.1 * std::max(tone, 0.0);
	const double r = x / (x + 2);
	return keying(ch) < std::min(VRTTY_KEYFLOOR, -VRTTY_KEYED * r * r);
}

// Is the channel's signal keyed at the speed it is decoded at? When it is,
// the bit is steady over the middle of each: all of it for a station well
// over the noise, 97.5 % at 9 dB under the noise in 2500 Hz, 93 % at 12 dB
// under. FSK of another speed has its own bit edges there: 75 baud RTTY,
// NAVTEX and SITOR-B (100 baud) 83 to 89 % however strong, 50 baud 94 %.
bool view_rtty::steady(int ch, double tone) const
{
	const RTTY_CHANNEL &c = channel[ch];
	if (c.eyes < VRTTY_EYEMIN) return false;
	// x as the spectrum has it, or as the keying shows it if less: other
	// signals beside a station (a strong neighbour's splatter) add power
	// at its tones, not to how it alternates between them.
	double x = 2.1 * std::max(tone, 0.0);
	const double k = keying(ch);
	if (k < 0) {
		const double r = std::min(sqrt(-k), 0.99);
		x = std::min(x, 2 * r / (1 - r));
	}
	const double least = x > 0 ? std::min(VRTTY_EYECAP, std::max(VRTTY_EYEFLOOR, 1 - VRTTY_EYE / x)) : 1;
	return c.eye / c.eyes >= least;
}

void view_rtty::Metric(int ch)
{
	if (!spectrum || !spectrum->measures_noise()) { fldigi_metric(ch); return; }
	RTTY_CHANNEL &c = channel[ch];
	const long m = spectrum->measurements();
	if (m != c.metric_at) {
		c.metric_at = m;
		Tones t, u;
		if (tones(c.frequency, VRTTY_HOLD_S, t) && tones(c.frequency, VRTTY_TAIL_S, u)) {
			const double weak = std::min(t.lo, t.hi);
			c.tone_short = (u.lo + u.hi) / 2;
			// held at half the squelch, and less sure of the signal than
			// to open: a station near the noise dips below the opening
			// figure now and then
			c.tones = weak >= squelch() / 2 && weak >= VRTTY_ZHOLD * t.sigma;
			c.hold = c.tones &&
				!(t.sigma_mid > 0 && t.mid > VRTTY_MIDHOLD * weak + VRTTY_ZMID * t.sigma_mid);
			// and its last moments: when a station stops, the long figure
			// stays up for seconds, and the decoder reads noise
			c.gate = c.hold && c.tone_short >= VRTTY_TAIL * weak && c.tone_short >= u.sigma / M_SQRT2 &&
				keyed(ch, (t.lo + t.hi) / 2) && steady(ch, (t.lo + t.hi) / 2);
			// Both tones there but not, it seems, where the channel is:
			// back to where the fine spectrum has them (centre), within a
			// baud of where it opened. (Unbounded, a channel opened on the
			// skirt of a strong station walked up it onto the station,
			// which another channel had.)
			if (c.tones && !c.hold) {
				const double f = centre(c.frequency);
				if (fabs(f - c.opened_at) <= rtty_baud && !taken(ch, f))
					c.frequency = f;
			}
		} else
			c.tones = c.hold = c.gate = false;
	}

	if (c.hold) c.held_once = true;
	if (c.state == RCVNG && !c.hold) {
		// A channel that opened on something it never held searches again
		// soon, not after the 15 s a station that went gets.
		c.timeout = c.held_once ? decode_hold() :
			(int)(VRTTY_SEARCH_S * samplerate / VRTTY_BLOCKSIZE);
		c.state = WAITING;
	}
	// The same station back within the hold carries on decoding.
	if (c.state == WAITING && c.hold) {
		c.timeout = 0;
		c.state = RCVNG;
	}
	count_down(ch);
}

void view_rtty::fldigi_metric(int ch)
{
	double delta = rtty_baud/2.0;
	// a host with no spectrum: no power anywhere (fldigi's waterfall gave 0
	// outside its span), so no channel opens
	double np = spectrum ? spectrum->power_density(channel[ch].frequency, delta) * 3000 / delta : 0;
	double sp =
		(spectrum ? spectrum->power_density(channel[ch].frequency - shift/2, delta) +
		            spectrum->power_density(channel[ch].frequency + shift/2, delta) : 0) + 1e-10;

	channel[ch].sigpwr = decayavg( channel[ch].sigpwr, sp, sp - channel[ch].sigpwr > 0 ? 2 : 16);

	channel[ch].noisepwr = decayavg( channel[ch].noisepwr, np, 16 );

	channel[ch].metric = CLAMP(channel[ch].sigpwr/channel[ch].noisepwr, 0.0, 100.0);

	if (channel[ch].state == RCVNG)
		if (channel[ch].metric < rtty_squelch) {
			channel[ch].timeout = decode_hold();
			channel[ch].state = WAITING;
		}
	// The same station back within the hold carries on decoding.
	if (channel[ch].state == WAITING && channel[ch].metric >= rtty_squelch) {
		channel[ch].timeout = 0;
		channel[ch].state = RCVNG;
	}
	count_down(ch);
}

// The hold of a channel whose signal has gone, counted down.
void view_rtty::count_down(int ch)
{
	if (channel[ch].timeout) {
		channel[ch].timeout--;
		if (!channel[ch].timeout) {
			bool keep = cfg.browser_keeps_text && channel[ch].textage > 0;
			if (keep && !channel[ch].held) {
				channel[ch].held = true;
				channel[ch].textfreq = channel[ch].frequency;
			}
			channel[ch].frequency = NULLFREQ;
			channel[ch].metric = 0;
			channel[ch].freqerr = 0;
			channel[ch].state = IDLE;
			if (!keep)
				clear_text(ch);
		}
	}
}

// With the Qt browser keeping text, a channel that lost its signal searches
// again after VDECODEHOLD seconds and its text stays until VIEWERtimeout.
// Otherwise both use VIEWERtimeout. Metric counts the hold down.
int view_rtty::decode_hold()
{
	int secs = cfg.VIEWERtimeout;
	if (cfg.browser_keeps_text && secs > VRTTY_DECODEHOLD)
		secs = VRTTY_DECODEHOLD;
	return secs * samplerate / VRTTY_BLOCKSIZE;
}

// find_signals counts this down, once per block.
int view_rtty::text_hold()
{
	return cfg.VIEWERtimeout * samplerate / VRTTY_BLOCKSIZE;
}

void view_rtty::clear_text(int ch)
{
	channel[ch].held = false;
	channel[ch].textage = 0;
	channel[ch].textfreq = NULLFREQ;
	viewclearchannel(ch);
}

void view_rtty::find_signals()
{
	if (!spectrum) return;		// nothing to find signals in
	for (int i = 0; i < cfg.VIEWERchannels; i++) {
		if (channel[i].state == RCVNG)
			channel[i].textage = text_hold();
		else if (channel[i].textage) {
			channel[i].textage--;
			if (!channel[i].textage && channel[i].held && channel[i].state == IDLE)
				clear_text(i);
		}
	}
	if (!spectrum->measures_noise()) { fldigi_find_signals(); return; }

	// SimpleDigi: a station is where both tones stand over the noise as
	// the host measures it, averaged over VRTTY_SEARCH_S (opens). fldigi
	// held the power in a few hertz at each tone, in one look at the
	// spectrum, against the power between them times 3000 / baud: a lone
	// station had to be 9 to 12 dB over the noise in 2500 Hz to be listed,
	// while the decoder reads it 6 dB under.
	{
		Tones t;
		if (!tones(1500, VRTTY_SEARCH_S, t)) return;	// no noise figure yet
	}
	for (int i = 0; i < cfg.VIEWERchannels; i++) {
		if (channel[i].state != IDLE) continue;
		int cf = base.LowFreqCutoff + 100 * i;
		if (cf < shift) cf = shift;
		double best = NULLFREQ, bestp = -1;
		for (int chf = cf; chf < cf + 100 - rtty_baud / 4; chf += 5) {
			if (!opens_at(chf)) continue;
			// band_snr's bins are 15.6 Hz apart: of the places that pass,
			// the one with most power at its weaker tone in the fine spectrum
			double p = fine(chf);
			if (p > bestp) { bestp = p; best = chf; }
		}
		if (best == NULLFREQ) continue;
		const double fine_best = centre(best);
		if (opens_at(fine_best)) best = fine_best;
		if (taken(i, best)) continue;
		channel[i].frequency = channel[i].opened_at = best;
		channel[i].freqerr = 0;
		channel[i].metric_at = -1;
		channel[i].tones = channel[i].hold = channel[i].gate = false;
		channel[i].held_once = false;
		key_reset(i);
		framer_reset(i);
		channel[i].rxstate = RTTY_RX_STATE_IDLE;
		channel[i].sigsearch = simpledigi::ModemBase::SIGSEARCH;
		channel[i].state = SRCHG;
		if (!channel[i].held)
			viewaddchr(i, (int)channel[i].frequency, 0);
	}
	for (int i = 1; i < cfg.VIEWERchannels; i++ )
		if (fabs(channel[i].frequency - channel[i-1].frequency) < rtty_baud/2) {
			if (channel[i].frequency == NULLFREQ)
				reset_channel(i);
			else
				clearch(i);
		}
}

// fldigi's search, for a host that does not measure the noise.
void view_rtty::fldigi_find_signals()
{
	double spwrhi = 0.0, spwrlo = 0.0, npwr = 0.0;
	double rtty_squelch = pow(10, cfg.VIEWER_rttysquelch / 10.0);
	for (int i = 0; i < cfg.VIEWERchannels; i++) {
		if (channel[i].state != IDLE) continue;
		int cf = base.LowFreqCutoff + 100 * i;
		if (cf < shift) cf = shift;
		double delta = rtty_baud / 8;
		for (int chf = cf; chf < cf + 100 - rtty_baud / 4; chf += 5) {
			spwrlo = spectrum->power_density(chf - shift/2, delta);
			spwrhi = spectrum->power_density(chf + shift/2, delta);
			npwr = (spectrum->power_density(chf, delta) * 3000 / rtty_baud) + 1e-10;
			if ((spwrlo / npwr > rtty_squelch) && (spwrhi / npwr > rtty_squelch)) {
				if (!i && (channel[i+1].state == SRCHG || channel[i+1].state == RCVNG)) break;
				if ((i == (cfg.VIEWERchannels -2)) &&
					(channel[i+1].state == SRCHG || channel[i+1].state == RCVNG)) break;
				if (i && (channel[i-1].state == SRCHG || channel[i-1].state == RCVNG)) break;
				if (i > 3 && (channel[i-2].state == SRCHG || channel[i-2].state == RCVNG)) break;
				channel[i].frequency = chf;
				framer_reset(i);
				channel[i].sigsearch = simpledigi::ModemBase::SIGSEARCH;
				channel[i].state = SRCHG;
				// Held text keeps its frequency until this one decodes.
				if (!channel[i].held)
					viewaddchr(i, (int)channel[i].frequency, 0);
				break;
			}
		}
	}
	// Two idle channels both read NULLFREQ and match here. Reset them
	// without touching the text a held channel still shows.
	for (int i = 1; i < cfg.VIEWERchannels; i++ )
		if (fabs(channel[i].frequency - channel[i-1].frequency) < rtty_baud/2) {
			if (channel[i].frequency == NULLFREQ)
				reset_channel(i);
			else
				clearch(i);
		}
}

void view_rtty::reset_channel(int ch)
{
	channel[ch].state = IDLE;
	channel[ch].rxstate = RTTY_RX_STATE_IDLE;
	channel[ch].rxmode = LETTERS;
	channel[ch].phaseacc = 0;
	channel[ch].frequency = NULLFREQ;
	channel[ch].poserr = channel[ch].negerr = 0.0;
}

void view_rtty::clearch(int ch)
{
	reset_channel(ch);
	clear_text(ch);
}

void view_rtty::clear()
{
	for (int ch = 0; ch < cfg.VIEWERchannels; ch++) {
		channel[ch].state = IDLE;
		channel[ch].rxstate = RTTY_RX_STATE_IDLE;
		channel[ch].rxmode = LETTERS;
		channel[ch].phaseacc = 0;
		channel[ch].frequency = NULLFREQ;
		channel[ch].poserr = channel[ch].negerr = 0.0;
		channel[ch].textage = 0;
		channel[ch].held = false;
		channel[ch].textfreq = NULLFREQ;
	}
}

int view_rtty::rx_process(const double *buf, int buflen)
{
	cmplx z, zmark, zspace, *zp_mark, *zp_space;
	bool &bit = rx_bit;
	int n = 0;

	reverse = owner->get_reverse();		// fldigi: the waterfall's Reverse() and USB()

	rtty_squelch = pow(10, cfg.VIEWER_rttysquelch / 10.0);

	for (int ch = 0; ch < cfg.VIEWERchannels; ch++) {
		if (channel[ch].state == IDLE)
			continue;
		if (channel[ch].sigsearch) {
			channel[ch].sigsearch--;
			if (!channel[ch].sigsearch)
				channel[ch].state = RCVNG;
		}

		for (int len = 0; len < buflen; len++) {
			z = cmplx(buf[len], buf[len]);

			zmark = mixer(channel[ch].mark_phase, channel[ch].frequency + shift/2.0, z);
			channel[ch].mark_filt->run(zmark, &zp_mark);

			zspace = mixer(channel[ch].space_phase, channel[ch].frequency - shift/2.0, z);
			n = channel[ch].space_filt->run(zspace, &zp_space);

// n loop
			if (n) Metric(ch);

			for (int i = 0; i < n; i++) {

				channel[ch].mark_mag = abs(zp_mark[i]);
				channel[ch].mark_env = decayavg (channel[ch].mark_env, channel[ch].mark_mag,
					(channel[ch].mark_mag > channel[ch].mark_env) ? symbollen / 4 : symbollen * 16);
				channel[ch].mark_noise = decayavg (channel[ch].mark_noise, channel[ch].mark_mag,
					(channel[ch].mark_mag < channel[ch].mark_noise) ? symbollen / 4 : symbollen * 48);
				channel[ch].space_mag = abs(zp_space[i]);
				channel[ch].space_env = decayavg (channel[ch].space_env, channel[ch].space_mag,
					(channel[ch].space_mag > channel[ch].space_env) ? symbollen / 4 : symbollen * 16);
				channel[ch].space_noise = decayavg (channel[ch].space_noise, channel[ch].space_mag,
					(channel[ch].space_mag < channel[ch].space_noise) ? symbollen / 4 : symbollen * 48);

				channel[ch].noise_floor = std::min(channel[ch].space_noise, channel[ch].mark_noise);
				key_add(ch, norm(zp_mark[i]), norm(zp_space[i]));

// clipped if clipped decoder selected
				double mclipped = 0, sclipped = 0;
				mclipped = channel[ch].mark_mag > channel[ch].mark_env ?
							channel[ch].mark_env : channel[ch].mark_mag;
				sclipped = channel[ch].space_mag > channel[ch].space_env ?
							channel[ch].space_env : channel[ch].space_mag;
				if (mclipped < channel[ch].noise_floor) mclipped = channel[ch].noise_floor;
				if (sclipped < channel[ch].noise_floor) sclipped = channel[ch].noise_floor;

// Optimal ATC
//				int v = (((mclipped - channel[ch].noise_floor) * (channel[ch].mark_env - channel[ch].noise_floor) -
//						(sclipped - channel[ch].noise_floor) * (channel[ch].space_env - channel[ch].noise_floor)) -
//				0.25 * ((channel[ch].mark_env - channel[ch].noise_floor) *
//						(channel[ch].mark_env - channel[ch].noise_floor) -
//						(channel[ch].space_env - channel[ch].noise_floor) *
//						(channel[ch].space_env - channel[ch].noise_floor)));
//				bit = (v > 0);
// Kahn Square Law demodulator (fldigi's browser)
//				bit = norm(zp_mark[i]) >= norm(zp_space[i]);
				// SimpleDigi: the decoder's (rtty.cxx), optimal ATC
				double ne = channel[ch].noise_floor;
				const double v = (mclipped - ne) * (channel[ch].mark_env - ne) -
					(sclipped - ne) * (channel[ch].space_env - ne) - 0.25 * (
					(channel[ch].mark_env - ne) * (channel[ch].mark_env - ne) -
					(channel[ch].space_env - ne) * (channel[ch].space_env - ne));
				bit = v > 0;

				channel[ch].mark_history[channel[ch].inp_ptr] = zp_mark[i];
				channel[ch].space_history[channel[ch].inp_ptr] = zp_space[i];
				channel[ch].inp_ptr = (channel[ch].inp_ptr + 1) % VIEW_MAXPIPE;

				// SimpleDigi: with cfg.rtty_framing the whole-frame
				// receiver reads the characters, as the decoder's does
				// (rtty.cxx). It hears the channel from when it opens, so
				// that it is in step when the channel starts to decode.
				bool got = false, afc_ok = true;
				cmplx afcm, afcs;
				if (cfg.rtty_framing) {
					RTTY_CHANNEL &c = channel[ch];
					bool framed = c.framer.push(reverse ? -v : v,
						conj(zp_mark[i]) * c.prev_zmark, conj(zp_space[i]) * c.prev_zspace);
					c.prev_zmark = zp_mark[i];
					c.prev_zspace = zp_space[i];
					if (c.state == RCVNG) {
						rx(ch, reverse ? !bit : bit, false);
						if (framed) {
							// The AFC follows every character, shown or
							// not, as with fldigi's receiver here.
							c.rxdata = (int)c.framer.data();
							show_char(ch);
							got = true;
							afcm = c.framer.afc_mark();
							afcs = c.framer.afc_space();
							// only on a stop bit plainly in its own tone: the
							// frames found in the noise after a station ends
							// would walk the AFC away
							afc_ok = reverse ? abs(afcs) >= 2 * abs(afcm)
							                 : abs(afcm) >= 2 * abs(afcs);
						}
					}
				} else if (channel[ch].state == RCVNG && rx( ch, reverse ? !bit : bit, true )) {
					got = true;
					int mp0 = channel[ch].inp_ptr - 2;
					int mp1 = mp0 + 1;
					if (mp0 < 0) mp0 += VIEW_MAXPIPE;
					if (mp1 < 0) mp1 += VIEW_MAXPIPE;
					afcm = conj(channel[ch].mark_history[mp1]) * channel[ch].mark_history[mp0];
					afcs = conj(channel[ch].space_history[mp1]) * channel[ch].space_history[mp0];
				}

				if (got && afc_ok) {
					if (channel[ch].sigsearch) channel[ch].sigsearch--;
					double ferr = (TWOPI * samplerate / rtty_baud) *
						(!reverse ? arg(afcm) : arg(afcs));
					// The whole-frame receiver reads the middle of the stop
					// bit, right that far off: taken at the limit, as the
					// decoder does. fldigi's reading there is noise.
					if (fabs(ferr) > rtty_baud / 2)
						ferr = cfg.rtty_framing ? copysign(rtty_baud / 2, ferr) : 0;
					if (spectrum && spectrum->measures_noise()) {
						// SimpleDigi: as the decoder does (rtty.cxx). fldigi's
						// browser moved by the whole error of each character,
						// which near the noise is mostly noise.
						channel[ch].freqerr = decayavg ( channel[ch].freqerr, ferr / 8,
							cfg.rtty_afcspeed == 0 ? 8 :
							cfg.rtty_afcspeed == 1 ? 4 : 1 );
						if (channel[ch].tones)
							channel[ch].frequency -= channel[ch].freqerr;
					} else {
						channel[ch].freqerr = decayavg ( channel[ch].freqerr, ferr / 4,
							cfg.rtty_afcspeed == 0 ? 8 :
							cfg.rtty_afcspeed == 1 ? 4 : 1 );
						if (channel[ch].metric > pow(10, cfg.VIEWER_rttysquelch / 10.0))
							channel[ch].frequency -= ferr;
					}
				}
			}
		}
	}

	find_signals();

	return 0;
}

char view_rtty::baudot_dec(int ch, unsigned char data)
{
	int out = 0;

	if (cfg.ITA2)
		figures = ITA2_figures;
	else
		figures = USTTY_figures;

	switch (data) {
	case 0x1F:		/* letters */
		channel[ch].rxmode = LETTERS;
		break;
	case 0x1B:		/* figures */
		channel[ch].rxmode = FIGURES;
		break;
	case 0x04:		/* unshift-on-space */
		if (cfg.UOSrx)
			channel[ch].rxmode = LETTERS;
		return ' ';
		break;
	default:
		if (channel[ch].rxmode == LETTERS)
			out = letters[data];
		else
			out = figures[data];
		break;
	}

	return out;
}

//=====================================================================
// RTTY transmit
//=====================================================================

int view_rtty::tx_process()
{
	return 0;
}

