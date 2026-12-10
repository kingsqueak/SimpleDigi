// ----------------------------------------------------------------------------
// viewpsk.cxx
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

// viewpsk is a multi channel psk decoder which allows the parallel processing
// of the complete audio spectrum from 200 to 3500 Hz in equal 100 Hz
// channels.  Each channel is separately decoded and the decoded characters
// passed to the user interface routines for presentation.  The number of
// channels can be up to and including 30.

#include <config.h>

#include <stdlib.h>
#include <stdio.h>

#include <ctype.h>
#include <climits>

#include "viewpsk.h"
#include "pskeval.h"
#include "pskcoeff.h"
#include "pskvaricode.h"
#include "misc.h"

//=====================================================================
// Change the following for DCD low pass filter adjustment
#define SQLCOEFF 0.01
//#define SQLDECAY 50
#define SQLDECAY 20

#define K		5
#define POLY1	0x17
#define POLY2	0x19

#define PSKR_K		7
#define PSKR_POLY1	0x6d
#define PSKR_POLY2	0x4f

//=====================================================================

viewpsk::viewpsk(pskeval* eval, trx_mode pskmode, const PskSettings &psk_settings,
				 const simpledigi::BaseSettings &base_settings,
				 simpledigi::EventSink *event_sink, const simpledigi::Modem *owning_modem)
	: cfg(psk_settings), base(base_settings), events(event_sink), owner(owning_modem)
{
	for (int i = 0; i < MAXCHANNELS; i++) {
		channel[i].fir1 = (C_FIR_filter *)0;
		channel[i].fir2 = (C_FIR_filter *)0;
		channel[i].dec = (viterbi *)0;
		channel[i].dec2 = (viterbi *)0;
		channel[i].Rxinlv = (interleave *)0;
		channel[i].Rxinlv2 = (interleave *)0;
		// init() does not set these, and the decoders read them before
		// they are set: they started as whatever the heap held, which in a
		// process that has just started is zeros. Now it is always zeros.
		// (Not in init(): that runs again when the number of channels
		// changes, and fldigi kept these then.)
		channel[i].metric = 0;
		channel[i].phase = 0;
		channel[i].averageamp = 0;
		channel[i].bitshreg = 0;
		channel[i].rxbitstate = 0;
		channel[i].symbolpair[0] = channel[i].symbolpair[1] = 0;
		channel[i].fecmet = channel[i].fecmet2 = 0;
		channel[i].bits = 0;
		channel[i].afcbits = 0;
		channel[i].waitcount = 0;
		channel[i].symno = 0;
		channel[i].pend_from = 0;
		channel[i].deciding = false;
		channel[i].opened = 0;
		channel[i].shown = false;
		channel[i].decide_by = 0;
		channel[i].quiet = 0;
		channel[i].retuned = false;
		channel[i].seen_to = LONG_MIN / 2;
		channel[i].seen_f = NULLFREQ;
	}
	clock = 0;
	hist.assign(VPSK_REPLAY_S * VPSKSAMPLERATE, 0.0);
	hist_at = hist_n = 0;
	declat = 0;
	replaying = false;

	evalpsk = eval;
	viewmode = MODE_PREV;
	restart(pskmode);
}

viewpsk::~viewpsk()
{
	for (int i = 0; i < MAXCHANNELS; i++) {
		if (channel[i].fir1) delete channel[i].fir1;
		if (channel[i].fir2) delete channel[i].fir2;
		if (channel[i].dec) delete channel[i].dec;
		if (channel[i].dec2) delete channel[i].dec2;
		if (channel[i].Rxinlv) delete channel[i].Rxinlv;
		if (channel[i].Rxinlv2) delete channel[i].Rxinlv2;
	}
}

void viewpsk::init()
{
	nchannels = cfg.VIEWERchannels;
	lowfreq = base.LowFreqCutoff;

	for (int i = 0; i < MAXCHANNELS; i++) {
		channel[i].phaseacc = 0;
		channel[i].prevsymbol = cmplx (1.0, 0.0);
		channel[i].quality = cmplx (0.0, 0.0);
		if (_pskr) {
		// MFSK varicode instead of psk
			channel[i].shreg = 1;
			channel[i].shreg2 = 1;
		} else {
			channel[i].shreg = 0;
			channel[i].shreg2 = 0;
		}
		channel[i].dcdshreg = 0;
		channel[i].dcdshreg2 = 0;
		channel[i].dcd = false;
		channel[i].bitclk = 0;
		channel[i].freqerr = 0.0;
		channel[i].timeout = 0;
		channel[i].frequency = NULLFREQ;
		channel[i].reset = false;
		channel[i].acquire = 0;
		channel[i].textage = 0;
		channel[i].held = false;
		channel[i].textfreq = NULLFREQ;
		for (int j = 0; j < 16; j++)
			channel[i].syncbuf[j] = channel[i].env[j] = 0.0;
		channel[i].envdepth = 0.0;
		channel[i].nsym = 0;
		channel[i].dmag_avg = 0.0;
		channel[i].qsoft[0] = channel[i].qsoft[1] = 128;
		channel[i].h1 = channel[i].h2 = 0;
		channel[i].synd = 0.0;
		channel[i].coh.reset();
		channel[i].tune.reset();
		channel[i].symno = 0;
		channel[i].pending.clear();
		channel[i].pend_from = 0;
		channel[i].deciding = false;
		channel[i].shown = false;
		channel[i].quiet = 0;
		channel[i].retuned = false;
		channel[i].seen_to = LONG_MIN / 2;
	}
	for (int i = 0; i < nchannels; i++)
		viewclearchannel(i);
	hist_at = hist_n = 0;

	evalpsk->clear();
	reset_all = false;
}

void viewpsk::restart(trx_mode pskmode)
{
	if (viewmode == pskmode) return;
	viewmode = pskmode;

	double			fir1c[FIRLEN+1];
	double			fir2c[FIRLEN+1];

	int idepth = 2;
	int isize = 2;

	_pskr = false;
	_qpsk = false;
	symbits = 1;

	switch (viewmode) {
	case MODE_PSK31:
		symbollen = 256;
		dcdbits = 32;
		break;

	case MODE_PSK63F:
		_pskr = true;
	case MODE_PSK63:
		symbollen = 128;
		dcdbits = 64;
		break;

	case MODE_PSK125R:
		_pskr = true;
		idepth = 40;  // 2x2x40 interleaver
	case MODE_PSK125:
		symbollen = 64;
		dcdbits = 128;
		break;

	case MODE_PSK250R:
		_pskr = true;
		idepth = 80;  // 2x2x80 interleaver
	case MODE_PSK250:
		symbollen = 32;
		dcdbits = 256;
		break;
	case MODE_PSK500R:
		_pskr = true;
		idepth = 160; // 2x2x160 interleaver
	case MODE_PSK500:
		symbollen = 16;
		dcdbits = 512;
		break;

	case MODE_QPSK31:
		symbollen = 256;
		_qpsk = true;
		symbits = 2;
		dcdbits = 32;
		break;
	case MODE_QPSK63:
		symbollen = 128;
		symbits = 2;
		_qpsk = true;
		dcdbits = 64;
		break;
	case MODE_QPSK125:
		symbollen = 64;
		symbits = 2;
		_qpsk = true;
		dcdbits = 128;
		break;
	case MODE_QPSK250:
		symbollen = 32;
		symbits = 2;
		_qpsk = true;
		dcdbits = 256;
		break;
	case MODE_QPSK500:
		symbollen = 16;
		symbits = 2;
		_qpsk = true;
		dcdbits = 512;
		break;

	default: // punt! mode not one of the above.
		symbollen = 512;
		dcdbits = 32;
		break;
	}

	// SimpleDigi: the decoder's filters (psk::init_modem): PSKcore's for 31
	// and 63 baud, sinc filters scaled to the symbol rate from 125 baud.
	// fldigi's browser had PSKcore's for every mode, whose first filter is
	// as wide in hertz whatever the mode: it cut away most of a 250 or 500
	// baud signal, which then never got a row.
	const bool sinc = symbollen <= 64;
	if (sinc) {
		wsincfilt(fir1c, 1.0 / symbollen, FIRLEN);
		wsincfilt(fir2c, 1.0 / 16.0, FIRLEN);
	} else {
		raisedcosfilt(fir1c, FIRLEN);
		for (int i = 0; i <= FIRLEN; i++)
			fir2c[i] = pskcore_filter[i];
	}
	const int firlen = sinc ? FIRLEN : FIRLEN + 1;

	for (int i = 0; i < MAXCHANNELS; i++) {
		if (channel[i].fir1) delete channel[i].fir1;
		channel[i].fir1 = new C_FIR_filter();
		channel[i].fir1->init(firlen, symbollen > 15 ? symbollen / 16 : 1, fir1c, fir1c);

		if (channel[i].fir2) delete channel[i].fir2;
		channel[i].fir2 = new C_FIR_filter();
		channel[i].fir2->init(firlen, 1, fir2c, fir2c);

		if (_qpsk) {
			if (channel[i].dec) delete channel[i].dec;
			channel[i].dec = new viterbi(K, POLY1, POLY2);

			if (channel[i].dec2) delete channel[i].dec2;
			channel[i].dec2 = 0;
		} else {
			if (channel[i].dec) delete channel[i].dec;
			channel[i].dec = new viterbi(PSKR_K, PSKR_POLY1, PSKR_POLY2);
			channel[i].dec->setchunksize(4);

			if (channel[i].dec2) delete channel[i].dec2;
			channel[i].dec2 = new viterbi(PSKR_K, PSKR_POLY1, PSKR_POLY2);
			channel[i].dec2->setchunksize(4);
		}

	// 2x2x(20,40,80,160)
		channel[i].Rxinlv = new interleave (isize, idepth, INTERLEAVE_REV);
	// 2x2x(20,40,80,160)
		channel[i].Rxinlv2 = new interleave (isize, idepth, INTERLEAVE_REV);

	}

	bandwidth = VPSKSAMPLERATE / symbollen;

	// SimpleDigi: where a character comes out (release). QPSK: one decode a
	// symbol, the traceback (K * 12) and a chunk of 8. PSK-R: each of its two
	// decoders decodes every other symbol (traceback PSKR_K * 12, chunks of
	// 4), after its deinterleaver, which holds a pair (size - 1) * size *
	// depth calls.
	if (_qpsk)
		declat = K * 12 + 8;
	else if (_pskr)
		declat = 2 * (PSKR_K * 12 + 4) +
			(viewmode == MODE_PSK63F ? 0 : 2 * (isize - 1) * isize * idepth);
	else
		declat = 0;

	init();
}

//=============================================================================
//========================= viewpsk receive routines ==========================
//=============================================================================

bool viewpsk::is_valid_char(int &c)
{
	if (c == '\n' || c == '\r') {
		c = ' ';
		return true;
	}
	if (c <= 0) return false;
	if (c > 0x7F) return false;
	if (iscntrl(c & 0xFF)) return false;
	return true;
}

// SimpleDigi: a character read. With the DCD open it is shown; shut, it is
// held until it opens (release), or until the channel lets the station go.
void viewpsk::emit(int ch, int c)
{
	if (!is_valid_char(c)) return;
	CHANNEL &chn = channel[ch];
	if (chn.dcd && !chn.deciding) {
		if (chn.symno >= chn.quiet)
			show(ch, c);
		return;
	}
	if (chn.pending.size() >= VPSK_PENDMAX)
		chn.pending.erase(chn.pending.begin());
	chn.pending.push_back({chn.symno, (char)c});
}

void viewpsk::show(int ch, char c)
{
	channel[ch].shown = true;
	viewaddchr(ch, (int)channel[ch].frequency, c);
}

// SimpleDigi: where a station began in channel ch's phase steps from symbol
// lo to now, or 0 if that is not clear (release, below); stat: how clearly,
// against VPSK_SPLIT.
long viewpsk::began(int ch, long lo, double &stat) const
{
	const CHANNEL &chn = channel[ch];
	stat = 0;
	const long n = chn.symno - lo + 1;
	if (n < 2 || chn.steps.empty()) return 0;
	const long w = std::min((long)sqldecay(), n);
	std::complex<double> q(0.0, 0.0);
	for (long j = chn.symno; j > chn.symno - w; j--)
		q += std::complex<double>(chn.steps[j % VPSK_SYMHIST]);
	const std::complex<double> dir = std::abs(q) > 0 ? std::conj(q) / std::abs(q) : 1.0;
	std::vector<double> cum(n + 1, 0.0);
	double sq = 0;
	for (long k = 0; k < n; k++) {
		const double x = (std::complex<double>(chn.steps[(lo + k) % VPSK_SYMHIST]) * dir).real();
		cum[k + 1] = cum[k] + x;
		sq += x * x;
	}
	// the split: the most of the steps' spread explained by two means
	double best = 0;
	long split = 0;
	for (long k = 1; k < n; k++) {
		const double m1 = cum[k] / k, m2 = (cum[n] - cum[k]) / (n - k);
		if (m2 <= m1) continue;
		const double d = (double)k * (n - k) / n * (m2 - m1) * (m2 - m1);
		if (d > best) {
			best = d;
			split = k;
		}
	}
	const double mean = cum[n] / n;
	const double var = std::max(sq / n - mean * mean, 1e-6);
	stat = best / var;
	return stat > VPSK_SPLIT ? lo + split : 0;
}

// SimpleDigi: the DCD has opened. The characters held since the channel took
// the station (or, once some of its text is shown, since the DCD last shut)
// are shown from where the station
// began, once that is clear, or at the latest sqldecay() symbols after the
// DCD opened (decide_by), or now; until then they, and what comes after
// them, are held (deciding). True when shown.
//
// Each symbol's phase step points one way on a PSK station; on noise it
// points any way, though filtered noise leans to small steps. Projected on
// the way the last sqldecay() of them point, the steps' mean is higher from
// where the station began than before it: the place that best splits them
// into two runs of different means is where it began, if the split is clear
// (VPSK_SPLIT) and before the DCD opened. A character then counts from the
// symbols that carry it, declat before it comes out, and those that come
// out later still carrying symbols from before are not shown either (quiet).
// If the split is not clear, as on a signal that was there all along (and
// on another mode's, which opens the DCD now and then), or some of the
// station's text is already shown, only what came out from the DCD's
// opening is shown, as before.
bool viewpsk::release(int ch, bool now)
{
	CHANNEL &chn = channel[ch];
	if (chn.pending.empty() || chn.steps.empty()) {
		chn.pending.clear();
		chn.deciding = false;
		return true;
	}
	const long lo = std::max(chn.pend_from + 1, chn.symno - VPSK_SYMHIST + 1);
	double stat;
	const long from = began(ch, lo, stat);
	const bool clear = from > 0;
	if (!clear && !now && chn.symno < chn.decide_by)
		return false;
	const bool atstart = clear && from <= chn.opened && !chn.shown;
	if (atstart)
		chn.quiet = from + declat;
	// A DCD that shut again before the start was clear: from the decoder's
	// delay (declat) after it opened. fldigi's browser ran
	// QPSK's and PSK-R's decoder only while the DCD was open, so a short
	// opening on another mode's signal printed little; reading it all
	// printed twice the nonsense from other modes in QPSK31.
	const long first = atstart ? from + declat : chn.opened + (now && !clear ? declat : 0);
	for (const CHANNEL::held_char &h : chn.pending)
		if (h.sym >= first)
			show(ch, h.c);
	chn.pending.clear();
	chn.deciding = false;
	return true;
}

void viewpsk::rx_bit(int ch, int bit)
{
	int c;
	channel[ch].shreg = (channel[ch].shreg << 1) | !!bit;
	if (_pskr) {
		// MFSK varicode instead of PSK Varicode
		if ((channel[ch].shreg & 7) == 1) {
			c = varidec(channel[ch].shreg >> 1);
			channel[ch].shreg = 1;
			// Voting at the character level
			if (channel[ch].fecmet >= channel[ch].fecmet2)
				emit(ch, c);
		}
	} else {
		if ((channel[ch].shreg & 3) == 0) {
			c = psk_varicode_decode(channel[ch].shreg >> 2);
			channel[ch].shreg = 0;
			emit(ch, c);
		}
	}
}

void viewpsk::rx_bit2(int ch, int bit)
{
	int c;

	channel[ch].shreg2 = (channel[ch].shreg2 << 1) | !!bit;
	// MFSK varicode instead of PSK Varicode
	if ((channel[ch].shreg2 & 7) == 1) {
		c = varidec(channel[ch].shreg2 >> 1);
		// Voting at the character level
		if (channel[ch].fecmet < channel[ch].fecmet2)
			emit(ch, c);
		channel[ch].shreg2 = 1;
	}
}

void viewpsk::rx_pskr(int ch, unsigned char symbol)
{
	int met;
	unsigned char twosym[2];
	unsigned char tempc;
	int c;

	// Accumulate the soft bits for the interleaver THEN submit to Viterbi
	// decoder in alternance so that each one is processed one bit later.
	// Only two possibilities for sync: current bit or previous one since
	// we encode with R = 1/2 and send encoded bits one after the other
	// through the interleaver.

	channel[ch].symbolpair[1] = channel[ch].symbolpair[0];
	channel[ch].symbolpair[0] = symbol;

	if (channel[ch].rxbitstate == 0) {
		// process bit 1
		// copy to avoid scrambling symbolpair for the next bit
		channel[ch].rxbitstate = 1;
		twosym[0] = channel[ch].symbolpair[0];
		twosym[1] = channel[ch].symbolpair[1];
		// De-interleave for Robust modes only
		if (viewmode != MODE_PSK63F) channel[ch].Rxinlv2->symbols(twosym);
		// pass de-interleaved bits pair to the decoder, reversed
		tempc = twosym[1];
		twosym[1] = twosym[0];
		twosym[0] = tempc;
		// Then viterbi decoder
		c = channel[ch].dec2->decode(twosym, &met);
		if (c != -1) {
			// FEC only take metric measurement after backtrace
			// Will be used for voting between the two decoded streams
			channel[ch].fecmet2 = decayavg(channel[ch].fecmet2, met, 20);
			rx_bit2(ch, c & 0x08);
			rx_bit2(ch, c & 0x04);
			rx_bit2(ch, c & 0x02);
			rx_bit2(ch, c & 0x01);
		}
	} else {
		// process bit 0
		// copy to avoid scrambling symbolpair for the next bit
		channel[ch].rxbitstate = 0;
		twosym[0] = channel[ch].symbolpair[0];
		twosym[1] = channel[ch].symbolpair[1];
		// De-interleave
		if (viewmode != MODE_PSK63F) channel[ch].Rxinlv->symbols(twosym);
		tempc = twosym[1];
		twosym[1] = twosym[0];
		twosym[0] = tempc;
		// Then viterbi decoder
		c = channel[ch].dec->decode(twosym, &met);
		if (c != -1) {
			channel[ch].fecmet = decayavg(channel[ch].fecmet, met, 20);
			rx_bit(ch, c & 0x08);
			rx_bit(ch, c & 0x04);
			rx_bit(ch, c & 0x02);
			rx_bit(ch, c & 0x01);
		}
	}
}

void viewpsk::rx_qpsk(int ch, int bits)
{
	unsigned char sym[2];
	int c;

	(void)bits;	// SimpleDigi: soft decisions (qpsk_softsymbols)
	sym[0] = channel[ch].qsoft[0];
	sym[1] = channel[ch].qsoft[1];

	// SimpleDigi: the parity check of the code (VQSYND), on every symbol;
	// the Viterbi decoder runs on every symbol too, as PSK-R's does, and
	// only the text waits for the DCD (emit).
	auto parity = [](unsigned v) { v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return (int)(v & 1); };
	channel[ch].h1 = ((channel[ch].h1 << 1) | (sym[0] > 128)) & 0x1f;
	channel[ch].h2 = ((channel[ch].h2 << 1) | (sym[1] > 128)) & 0x1f;
	const int fail = parity(channel[ch].h1 & POLY2) ^ parity(channel[ch].h2 & POLY1);
	channel[ch].synd = decayavg(channel[ch].synd, fail ? -1.0 : 1.0, sqldecay());
	if (channel[ch].checks.empty())
		channel[ch].checks.assign(VPSK_SYMHIST, 0);
	channel[ch].checks[channel[ch].symno % VPSK_SYMHIST] = fail ? -1 : 1;

	c = channel[ch].dec->decode(sym, NULL);

	if (c != -1) {
		rx_bit(ch, c & 0x80);
		rx_bit(ch, c & 0x40);
		rx_bit(ch, c & 0x20);
		rx_bit(ch, c & 0x10);
		rx_bit(ch, c & 0x08);
		rx_bit(ch, c & 0x04);
		rx_bit(ch, c & 0x02);
		rx_bit(ch, c & 0x01);
	}
}

void viewpsk::afc(int ch)
{
	if (channel[ch].dcd == true || channel[ch].acquire) {
		double error;
		double lower_bound = (lowfreq + ch * 100) - bandwidth;
		if (lower_bound < bandwidth) lower_bound = bandwidth;
		double upper_bound = lowfreq + (ch+1)*100 + bandwidth;

		error = (channel[ch].phase - channel[ch].afcbits * M_PI / 2);
		if (error < M_PI / 2.0) error += 2 * M_PI;
		if (error > M_PI / 2.0) error -= 2 * M_PI;
		// SimpleDigi: fldigi's browser moved a 16th of the error every
		// symbol in every mode: in PSK31 half a second's worth, in PSK125
		// an eighth. Near the noise the faster modes wandered off the
		// carrier and lost text the decoder read; PSK31 itself lost none. With
		// the DCD on, every mode moves as PSK31 does in a second; while
		// the channel takes a new station, a 16th a symbol, to pull in.
		error *= (VPSKSAMPLERATE / (symbollen * 2 * M_PI)) /
			(channel[ch].dcd ? 16.0 * 256 / symbollen : 16.0);
		channel[ch].frequency -= error;
		channel[ch].frequency = CLAMP(channel[ch].frequency, lower_bound, upper_bound);
	}
	if (channel[ch].acquire) channel[ch].acquire--;
}

void viewpsk::clearch(int n)
{
	channel[n].reset = true;
	evalpsk->clear();
}

void viewpsk::clear()
{
	for (int i = 0; i < nchannels; i++)
		channel[i].reset = true;
	evalpsk->clear();
}

// Called while a channel decodes. With the Qt browser keeping text, the
// channel searches again after VPSK_DECODEHOLD seconds without a signal and
// its text stays until VIEWERtimeout. Otherwise both use VIEWERtimeout.
void viewpsk::hold(int ch)
{
	int secs = cfg.VIEWERtimeout;
	if (cfg.browser_keeps_text && secs > VPSK_DECODEHOLD)
		secs = VPSK_DECODEHOLD;
	channel[ch].timeout = secs * VPSKSAMPLERATE / VPSK_BLOCKSIZE;
	channel[ch].textage = cfg.VIEWERtimeout * VPSKSAMPLERATE / VPSK_BLOCKSIZE;
}

void viewpsk::clear_text(int ch)
{
	channel[ch].held = false;
	channel[ch].textage = 0;
	channel[ch].textfreq = NULLFREQ;
	viewclearchannel(ch);
	viewaddchr(ch, NULLFREQ, 0);
}

inline void viewpsk::timeout_check()
{
	for (int ch = 0; ch < nchannels; ch++) {
		if (channel[ch].timeout) channel[ch].timeout--;
		if (channel[ch].textage) channel[ch].textage--;
		if (channel[ch].frequency == NULLFREQ) {
			if (channel[ch].reset) {
				channel[ch].reset = false;
				if (channel[ch].held)
					clear_text(ch);
			} else if (channel[ch].held && !channel[ch].textage)
				clear_text(ch);
			continue;
		}
		// SimpleDigi: two channels on one station. fldigi took them for one
		// only closer than a bandwidth, and let the upper one go. But the
		// channel beside a strong BPSK station also locks one baud off it
		// (the carrier then turns a whole cycle a symbol, and the phase steps
		// look right), exactly a bandwidth away, and reads it again, badly:
		// the station was listed twice. Such a channel has clearly less of
		// the signal's power than its neighbour, and goes. Two channels a
		// baud or more apart with like power are two stations and both stay,
		// as in fldigi: a weak station beside another is still worth reading.
		bool dup = false;
		if (ch && channel[ch-1].frequency != NULLFREQ) {
			const double df = fabs(channel[ch-1].frequency - channel[ch].frequency);
			const int loser = df < 1.3 * bandwidth ? dup_loser(ch - 1, ch, df < bandwidth) : -1;
			if (loser == ch - 1)
				drop(ch - 1, false);
			else if (loser == ch)
				dup = true;
		}
		if (channel[ch].reset || dup || (!channel[ch].timeout && !channel[ch].acquire))
			drop(ch, !channel[ch].reset && !dup &&
				cfg.browser_keeps_text && channel[ch].textage > 0);
	}
}

// A channel stops searching or decoding; keep: its text stays (held) until
// VIEWERtimeout.
void viewpsk::drop(int ch, bool keep)
{
	if (keep && !channel[ch].held) {
		channel[ch].held = true;
		channel[ch].textfreq = channel[ch].frequency;
	}
	channel[ch].reset = false;
	channel[ch].dcd = 0;
	channel[ch].frequency = NULLFREQ;
	channel[ch].acquire = 0;
	channel[ch].pending.clear();
	channel[ch].deciding = false;
	if (!keep)
		clear_text(ch);
}

// Of two neighbouring channels, the one to let go, or -1 to keep both: the
// one with clearly less of the signal's power at its frequency (off a
// station's middle). Two closer than a bandwidth (same) are one station
// whatever their power: then one that is not decoding, else the upper one
// (as fldigi).
int viewpsk::dup_loser(int lo, int hi, bool same) const
{
	const double pl = evalpsk ? evalpsk->power_at((int)channel[lo].frequency) : 0.0;
	const double ph = evalpsk ? evalpsk->power_at((int)channel[hi].frequency) : 0.0;
	if (pl > 1.25 * ph) return hi;
	if (ph > 1.25 * pl) return lo;
	if (!same) return -1;
	if (channel[lo].dcd != channel[hi].dcd) return channel[lo].dcd ? hi : lo;
	return hi;
}

// SimpleDigi: how much a channel's envelope swings at the symbol rate, for
// the DCD (rx_symbol). A PSK signal dips where its phase changes, once a
// symbol; noise spreads over every rate, and another mode's tones keep a
// steady envelope or swing at their own rate, which averages away here. env
// holds the envelope at each of the steps of a symbol, slowly averaged; its
// first harmonic against its mean is 0 for a flat one.
void viewpsk::envelope(int ch, int steps)
{
	double re = 0, im = 0, dc = 0;
	for (int k = 0; k < steps; k++) {
		re += channel[ch].env[k] * cos(2 * M_PI * k / steps);
		im += channel[ch].env[k] * sin(2 * M_PI * k / steps);
		dc += channel[ch].env[k];
	}
	channel[ch].envdepth = dc > 0 ? sqrt(re * re + im * im) / dc : 0;
	channel[ch].nsym++;
}

// SimpleDigi: over how many symbols the DCD's quality is averaged. At
// fldigi's SQLDECAY (20) the DCD kept dropping on stations near the noise
// that the decoder still read, and their text was lost or split over two
// rows; QPSK's quality (its phase steps times four) is noisier still at the
// same S/N, and PSK-R's FEC reads through more phase noise than BPSK's text
// does. Over more symbols the quality is steadier; the threshold drops in
// step (rx_symbol), so that noise alone, whose quality shrinks the same way,
// opens it no more often than BPSK's. A new channel gets as many symbols
// again to show its signal (findsignals).
//
// The faster modes average over as many seconds as the slowest of their
// kind (PSK31, QPSK31, PSK125R), not as many symbols: over 140 symbols,
// 2.2 s of QPSK63, the DCD of a station 10 dB under the noise in 2.5 kHz
// was open a third of the time, and the browser read a fifth of what the
// decoder did; over 4.5 s, as QPSK31, about two thirds of it.
int viewpsk::sqldecay() const
{
	const int base = _pskr ? 10 * VDCDDECAY : _qpsk ? 4 * VDCDDECAY : VDCDDECAY;
	return base * (_pskr ? 64 : 256) / symbollen;
}

// SimpleDigi: the envelope test likewise: averaged over as many seconds in
// every mode as over VENVDECAY symbols of PSK31. Its reading of noise and of
// other modes then shrinks with the averaging, and a weak station's swing
// does not: the thresholds come down by the fourth root of the symbol rate
// against PSK31's (BPSK63 at -12 dB read a quarter of its text, now three
// fifths; with the square root, other modes were read as PSK in the wide
// ones).
int viewpsk::envdecay() const
{
	return VENVDECAY * 256 / symbollen;
}

double viewpsk::envthreshold() const
{
	return pow(256.0 / symbollen, -0.25);
}

void viewpsk::findsignals()
{
	if (!evalpsk) return;
	// SimpleDigi: the squelch is how far a peak must stand over the noise,
	// measured over about a bandwidth (pskeval::sigdensity). Over a wider
	// one the noise is smoother: its highest reading in two minutes of
	// noise alone fell from 4.8 for PSK31 to 1.0 for PSK125 and 0.4 for
	// PSK500, nearly as bandwidth to the power -0.8. The same squelch shut
	// out every station of a mode 250 Hz wide; now each mode stands as far
	// over its own noise as PSK31 does.
	double level = cfg.VIEWER_psksquelch - 8.0 * log10(bandwidth / 31.25);
	int nomfreq = 0;
	int lfreq = 0;
	int hfreq = 0;
	int ftest;
	int f1, f2;

	timeout_check();

	for (int i = 0; i < nchannels; i++) {
		nomfreq = lowfreq + 100 * i;
		lfreq = nomfreq - 20;
		hfreq = nomfreq + 120; // suppress detection outside of this range
		// SimpleDigi: BPSK's AFC cannot see an error of a whole baud (the
		// carrier then turns a whole cycle a symbol, and every phase step
		// looks right), so a channel that came on a station a baud off its
		// middle stayed there, reading it badly. The spectrum shows where
		// the middle is: a decoding channel that far from it, with clearly
		// less of the signal's power where it is, goes there.
		if (channel[i].dcd && channel[i].frequency != NULLFREQ) {
			const double fc = channel[i].frequency;
			int fm = (int)fc;
			if (evalpsk->peak(fm, (int)(fc - bandwidth), (int)(fc + bandwidth), level) &&
				fabs(fm - fc) > 0.6 * bandwidth && fm >= lfreq && fm < hfreq &&
				evalpsk->power_at(fm) > 1.25 * evalpsk->power_at((int)fc)) {
				channel[i].frequency = fm;
			}
		}
		if (!channel[i].dcd && !channel[i].timeout) {
			// SimpleDigi: a channel searches where it may take a station
			// (lfreq to hfreq). fldigi searched from half a bandwidth below
			// its spot, 100 Hz up, and kept only what fell in that range:
			// for PSK31 nearly the same, but a station of a wider mode was
			// found in less of it, and one 250 Hz wide or more never. Nor
			// did fldigi look below two bandwidths, 1000 Hz for BPSK500;
			// edge keeps a station's lower side inside the band.
			const int edge = (int)std::max(2 * 31.25, 0.6 * bandwidth + 20);
			if (!channel[i].acquire) {
				channel[i].frequency = NULLFREQ;
				f1 = std::max(lfreq, edge);
				f2 = hfreq;
				ftest = (f1 + f2) / 2;
			} else {
				if (channel[i].frequency < lfreq || channel[i].frequency >= hfreq)
					channel[i].frequency = nomfreq + 50;
				ftest = channel[i].frequency;
				f1 = ftest - bandwidth;
				f2 = ftest + bandwidth;
				if (f1 < edge) {
					f1 = edge;
					f2 = f1 + bandwidth;
				}
			}
			if (evalpsk->peak(ftest, f1, f2, level)) {
				if (ftest < lfreq || ftest >= hfreq) goto nexti;
				f1 = ftest - bandwidth;
				f2 = ftest + bandwidth;
				if (evalpsk->peak(ftest, f1, f2, level)) {
					if (ftest < lfreq || ftest >= hfreq) goto nexti;
					if (i && 
						(channel[i-1].dcd || channel[i-1].acquire || channel[i-1].timeout) && 
						fabs(channel[i-1].frequency - ftest) < bandwidth) goto nexti;
					if ((i < nchannels - 1) &&
						(channel[i+1].dcd || channel[i+1].acquire || channel[i+1].timeout) &&
						fabs(channel[i+1].frequency - ftest) < bandwidth) goto nexti;
					// SimpleDigi: a new station starts its measures afresh
					// (take). While the channel takes it, the search finds it
					// again every block and only moves the frequency: it
					// emptied them every block, so the envelope test never
					// began and the quality of a weak station never built up.
					// Once the station's own phase steps have placed it, the
					// search leaves it be.
					if (!channel[i].acquire)
						take(i, ftest);
					else if (!channel[i].retuned) {
						channel[i].frequency = ftest;
						channel[i].freqerr = 0.0;
						channel[i].metric = 0.0;
					}
				}
			}
		}
nexti: ;
	}
}

// SimpleDigi: the DCD is open on a station: a different one in this slot
// replaces the text kept from the last one. The same station coming back
// keeps its QSO.
void viewpsk::claim(int ch)
{
	if (!channel[ch].held) return;
	if (fabs(channel[ch].textfreq - channel[ch].frequency) > bandwidth) {
		viewclearchannel(ch);
		viewaddchr(ch, (int)channel[ch].frequency, 0);
	}
	channel[ch].held = false;
	channel[ch].textfreq = NULLFREQ;
}

void viewpsk::rx_symbol(int ch, cmplx symbol)
{
	int n = 2; // psk
	unsigned char softbit = 128;
	double softangle;
	double softamp;
	double sigamp = norm(symbol);

	const cmplx dsym = conj(channel[ch].prevsymbol) * symbol;
	channel[ch].phase = arg ( dsym );
	const bool wasdcd = channel[ch].dcd;
	// SimpleDigi: BPSK and PSK-R read against the carrier, as the decoder
	// (psk::rx_symbol). The channel's own tuning steps (the AFC, a move to
	// the station's middle) turn the reference too.
	const bool coherent = cfg.PSKcoherent && !_qpsk;
	double cphase = 0.0;
	if (coherent) {
		channel[ch].tune.push(channel[ch].frequency);
		cphase = channel[ch].coh.phase(symbol, channel[ch].prevsymbol,
			channel[ch].tune.late(symbollen, FIRLEN), (double)symbollen / VPSKSAMPLERATE);
	}
	channel[ch].prevsymbol = symbol;

	if (channel[ch].phase < 0)
		channel[ch].phase += 2 * M_PI;

	// SimpleDigi: this symbol's phase step, for finding where a station began
	// (release)
	if (_qpsk) n = 4;
	if (channel[ch].steps.empty())
		channel[ch].steps.assign(VPSK_SYMHIST, std::complex<float>(0.0f, 0.0f));
	channel[ch].symno++;
	channel[ch].steps[channel[ch].symno % VPSK_SYMHIST] =
		std::complex<float>((float)cos(n * channel[ch].phase), (float)sin(n * channel[ch].phase));

	if (_qpsk) {
		channel[ch].bits = ((int) (channel[ch].phase / M_PI_2 + 0.5)) & (n-1);
		qpsk_softsymbols(ch, dsym);
		channel[ch].afcbits = channel[ch].bits;
	} else {
		// The AFC and the DCD's quality keep the symbol-to-symbol phase; the
		// bits and soft bits take the coherent one.
		const double rphase = coherent ? cphase : channel[ch].phase;
		channel[ch].afcbits = (((int) (channel[ch].phase / M_PI + 0.5)) & (n-1)) << 1;
		channel[ch].bits = (((int) (rphase / M_PI + 0.5)) & (n-1)) << 1;

	// hard decode if needed
	// softbit = (bits & 2) ? 0 : 255;  
	// reversed as we normally pass "!bits" when hard decoding
	// Soft decode section below
		// SimpleDigi: the soft bit as the decoder (psk::rx_symbol) makes it.
		// fldigi's browser had its own: a weak symbol only, not a strong
		// one, counted as less sure, and every bit's value was squeezed
		// into the middle half of the scale.
		channel[ch].averageamp = decayavg(channel[ch].averageamp, sigamp, SQLDECAY);
		if (sigamp > 0 && channel[ch].averageamp > 0) {
			if (sigamp > channel[ch].averageamp)
				softamp = clamp( sqrt(sigamp / channel[ch].averageamp), 1.0, 1e6);
			else
				softamp = clamp( sqrt(channel[ch].averageamp / sigamp), 1.0, 1e6);
		} else {
			softamp = 2; // arbritary number (50% impact)
		}
		double alpha = rphase / M_PI;
		if (alpha > 1.0) alpha = 2.0 - alpha;
		softangle = 127.0 - 255.0 * alpha;
		softbit = (unsigned char) ((softangle / ( 1.0 + softamp / 2.0)) + 128);
	}

	channel[ch].dcdshreg <<= (symbits + 1);
	channel[ch].dcdshreg |= channel[ch].bits;

	switch (channel[ch].dcdshreg) {

	// bpsk DCD on

		case 0xAAAAAAAA:	/* DCD on by preamble */
			if (_pskr) break;
			if (!channel[ch].dcd)
				viewaddchr(ch, (int)channel[ch].frequency, 0);
			channel[ch].dcd = 1;
			channel[ch].quality = cmplx (1.0, 0.0);
			channel[ch].metric = 100;
			hold(ch);
			channel[ch].acquire = 0;
			break;

	// pskr DCD on (SimpleDigi: all four, as the decoder: the FEC pipeline
	// is flushed with alternating 1/0, which can land in four phases)
		case 0x0A0A0A0A:
		case 0x28282828:
		case 0xA0A0A0A0:
		case 0x82828282:
			if (!_pskr) break;
			if (!channel[ch].dcd)
				viewaddchr(ch, (int)channel[ch].frequency, 0);
			channel[ch].dcd = 1;
			channel[ch].quality = cmplx (1.0, 0.0);
			channel[ch].metric = 100;
			hold(ch);
			channel[ch].acquire = 0;
			break;

	case 0:			/* DCD off by postamble */
		if (_pskr) break;	// SimpleDigi: PSK-R has none (as the decoder)
		channel[ch].dcd = false;
		channel[ch].quality = cmplx (0.0, 0.0);
		channel[ch].metric = 0;
		channel[ch].acquire = 0;
		break;

	default:
		channel[ch].quality = cmplx (
			decayavg(channel[ch].quality.real(), cos(n*channel[ch].phase), sqldecay()),
			decayavg(channel[ch].quality.imag(), sin(n*channel[ch].phase), sqldecay()));
		channel[ch].metric = norm(channel[ch].quality);
		// SimpleDigi: steady phase steps alone also come from any steady
		// tone (an FSK mode's, a carrier), and with the squelch low enough
		// to list stations near the noise, the browser filled with other
		// modes read as PSK. A PSK station's envelope also dips at its
		// phase changes, in step with its symbols; theirs does not. It
		// must dip clearly to open the DCD (VENVON), less to hold it.
		// QPSK also opens on its code's parity check (VQSYND), which reads
		// stations some 2 dB weaker; the squelch moves it as it moves the
		// quality's threshold.
		const double sqf = (cfg.VIEWER_psksquelch + 6.0) / 3.0;
		const bool code = _qpsk && channel[ch].synd > sqf * VQSYND / sqrt((double)sqldecay()) * (channel[ch].dcd ? VQSYNDHOLD : 1.0);
		if ((code || channel[ch].metric > (cfg.VIEWER_psksquelch + 6.0)/26.0 * SQLDECAY / sqldecay() * (channel[ch].dcd ? (_qpsk ? VQPSKHOLD : VDCDHOLD) : 1.0)) &&
			(channel[ch].nsym < VENVWARM || channel[ch].envdepth >= (channel[ch].dcd ? VENVMIN : VENVON) * envthreshold())) {
			channel[ch].dcd = true;
		} else {
			channel[ch].dcd = false;
		}
	}

	if (channel[ch].dcd == true) {
		if (!replaying)
			claim(ch);
		if (!wasdcd) {
			channel[ch].deciding = !channel[ch].pending.empty();
			channel[ch].opened = channel[ch].symno;
			channel[ch].decide_by = channel[ch].symno + sqldecay();
		}
		if (channel[ch].deciding && !replaying && (!wasdcd || !(channel[ch].symno & 7)))
			release(ch, false);
		hold(ch);
		channel[ch].acquire = 0;
	} else if (wasdcd) {
		// SimpleDigi: what comes out now is held (release): from here, once
		// some of the station's text is shown; before, the station is still
		// being looked for, and what was held stays.
		if (channel[ch].deciding && !replaying)
			release(ch, true);
		channel[ch].deciding = false;
		if (channel[ch].shown) {
			channel[ch].pending.clear();
			channel[ch].pend_from = channel[ch].symno;
		}
	}
	// SimpleDigi: BPSK's characters are read whether or not the DCD is open,
	// so that the varicode stays in step; emit() holds them while it is shut.
	if (!_qpsk && !_pskr) rx_bit(ch, !channel[ch].bits);
	// SimpleDigi: PSK-R's deinterleaver and Viterbi decoder run on every
	// symbol, as in the decoder; only the text waits for the DCD (rx_bit).
	// Fed only while the DCD was on, they lost their place at every dropout
	// and read nonsense until they had filled again.
	if (_pskr) rx_pskr(ch, softbit);
	if (_qpsk) rx_qpsk(ch, channel[ch].bits);
}

// SimpleDigi: QPSK soft decisions, as the decoder's (psk::qpsk_softsymbols):
// the Viterbi decoder had only hard 0/255 here. d is the differential phasor.
void viewpsk::qpsk_softsymbols(int ch, cmplx d)
{
	channel[ch].dmag_avg = decayavg(channel[ch].dmag_avg, abs(d), 32);
	const double ref = channel[ch].dmag_avg > 1e-30 ? channel[ch].dmag_avg : 1.0;
	const bool reverse = owner->get_reverse();
	const double m[4] = { d.real(), d.imag(), -d.real(), -d.imag() };
	double one[2] = { -1e300, -1e300 }, zero[2] = { -1e300, -1e300 };
	for (int k = 0; k < 4; k++) {
		int b = !reverse ? ((4 - k) & 3) : k;
		for (int i = 0; i < 2; i++) {
			bool hi = i == 0 ? (b & 1) : !(b & 2);	// sym[1] is 255 for a top bit of 0
			if (hi) one[i] = std::max(one[i], m[k]);
			else zero[i] = std::max(zero[i], m[k]);
		}
	}
	for (int i = 0; i < 2; i++)
		channel[ch].qsoft[i] = (unsigned char)CLAMP(128.0 + VQPSK_SOFT_SCALE * (one[i] - zero[i]) / ref, 0.0, 255.0);
}

// SimpleDigi: a channel takes a station the search found at f Hz
// (findsignals). It starts on the last VPSK_REPLAY_S seconds of audio, which
// hold the station's start, as if it had been listening there all along
// (VPSK_REPLAY_S). Its AFC waits for the DCD there (demod, afc): pulling in
// at once, as on taking a station, it followed the noise before the station
// began, off the station, and the DCD opened on noise. But the search places
// a weak station only to a third of a bandwidth or so, or on one of the two
// tones of its preamble, half a baud to one side; the station's first
// characters were lost while the AFC pulled in, or the channel read its side
// and kept the channel beside from it. So trial passes over the last
// VPSK_TRIAL_S of the audio, showing nothing, place the station from its
// phase steps first, and the channel then starts there. A station that is
// then another channel's goes to that one.
void viewpsk::take(int ch, int f)
{
	CHANNEL &chn = channel[ch];
	// The same signal again, soon after the channel let it go without its
	// DCD opening: read only the audio it has not read yet. Reading the rest
	// again gave another mode's signal one more chance to open the DCD each
	// time (a QPSK31 channel watches a signal for 10 s before it lets go,
	// and takes it again a second later), and cost seconds of audio.
	const long unseen = clock - chn.seen_to;
	if (unseen < hist_n && fabs(f - chn.seen_f) < bandwidth / 2) {
		start(ch, f, (int)unseen, true);
		return;
	}
	const CHANNEL fresh = chn;
	simpledigi::EventSink *sink = events;
	events = nullptr;
	// After a pass that starts at fk: the average of the last phase steps,
	// over as long as PSK31's DCD takes (the same time in every mode), and
	// how clearly a station is there: the length of that average (BPSK), or
	// how much more often than not QPSK's code checked (VQSYND).
	const long win = VDCDDECAY * 256 / symbollen;
	const int trial = std::min(hist_n, (int)(VPSK_TRIAL_S * VPSKSAMPLERATE));
	auto score = [&](double fk, std::complex<double> &q) {
		start(ch, fk, trial, false);
		const long w = std::min(win, chn.symno);
		q = 0.0;
		long c = 0;
		for (long j = chn.symno; j > chn.symno - w; j--) {
			q += std::complex<double>(chn.steps[j % VPSK_SYMHIST]);
			if (_qpsk && !chn.checks.empty()) c += chn.checks[j % VPSK_SYMHIST];
		}
		if (w > 0) q /= (double)w;
		return _qpsk ? (w > 0 ? (double)c / w : 0.0) : std::abs(q);
	};
	const int n = _qpsk ? 4 : 2;
	// The channel's frequency over the station's turns its phase this much
	// a symbol, n times that in its phase steps (rx_symbol).
	auto placed = [&](const std::complex<double> &q) {
		return chn.frequency - std::arg(q) / (n * 2 * M_PI) * bandwidth;
	};
	const double sig = VPSK_SIG / sqrt((double)win);
	std::complex<double> q;
	double best = score(f, q);
	double fs = f;
	bool retuned = false;
	if (std::abs(q) > sig) {
		fs = placed(q);
		best = score(fs, q);
		retuned = true;
	}
	// The steps repeat every 1/n baud, and the search may place a weak
	// station further out than that: its preamble shows as two tones half a
	// baud either side of it. The station is where BPSK's steps are clearly
	// steadier, or where QPSK's code checks clearly more often; there, its
	// own steps place it.
	const double f0 = fs;
	for (int k = -n / 2; k <= n / 2; k++) {
		if (!k) continue;
		const double fk = f0 + k * bandwidth / n;
		std::complex<double> qk;
		const double m = score(fk, qk);
		if (m > best + sig && (_qpsk || m > VPSK_ALIAS * best)) {
			best = m;
			fs = fk;
			q = qk;
			retuned = true;
		}
	}
	if (fs != f0 && std::abs(q) > sig) {
		score(fs, q);
		fs = placed(q);
	}
	events = sink;
	{
		std::vector<std::complex<float>> steps = std::move(chn.steps);
		chn = fresh;
		chn.steps = std::move(steps);
	}
	if (in_slot(ch, fs)) {
		start(ch, fs, hist_n, true);
		chn.retuned = retuned;
		return;
	}
	// Another channel's: this one searches again in a second.
	chn.frequency = NULLFREQ;
	chn.acquire = 0;
	chn.dcd = false;
	chn.pending.clear();
	chn.deciding = false;
	chn.timeout = VPSKSAMPLERATE / VPSK_BLOCKSIZE;
	const int to = (int)floor((fs - lowfreq - 50) / 100.0 + 0.5);
	if (to < 0 || to >= nchannels || !in_slot(to, fs)) return;
	const CHANNEL &dest = channel[to];
	if (dest.frequency != NULLFREQ || dest.acquire || dest.timeout || dest.dcd) return;
	for (int k = to - 1; k <= to + 1; k += 2)
		if (k >= 0 && k < nchannels && k != ch && channel[k].frequency != NULLFREQ &&
			(channel[k].dcd || channel[k].acquire || channel[k].timeout) &&
			fabs(channel[k].frequency - fs) < bandwidth)
			return;
	start(to, fs, hist_n, true);
	channel[to].retuned = retuned;
}

// Whether channel ch may take a station at f Hz (findsignals: from 20 Hz under
// its spot to 20 over the next, and its lower side inside the band).
bool viewpsk::in_slot(int ch, double f) const
{
	const int nomfreq = lowfreq + 100 * ch;
	const double edge = std::max(2 * 31.25, 0.6 * bandwidth + 20);
	return f >= nomfreq - 20 && f < nomfreq + 120 && f >= edge;
}

// A channel starts on the station at f Hz, over the audio kept (take); then,
// if its DCD has not opened, it has as long to open it as from taking a
// station before (QPSK's parity check twice as long, to show itself).
void viewpsk::start(int ch, double f, int samples, bool live)
{
	CHANNEL &chn = channel[ch];
	chn.frequency = f;
	chn.freqerr = 0.0;
	chn.metric = 0.0;
	for (int k = 0; k < 16; k++) chn.env[k] = 0.0;
	chn.envdepth = 0.0;
	chn.nsym = 0;
	chn.quality = cmplx(0.0, 0.0);
	chn.h1 = chn.h2 = 0;
	chn.synd = 0.0;
	chn.coh.reset();
	chn.tune.reset();
	chn.retuned = false;
	chn.shown = false;
	replaying = true;
	replay_pass(ch, samples);
	replaying = false;
	if (!live) return;
	// Through the audio kept: held text is shown if the DCD is open now (or
	// opens later), from where the station began.
	if (chn.dcd) {
		claim(ch);
		if (chn.deciding)
			release(ch, false);
	}
	if (!chn.dcd)
		chn.acquire = 2 * 8000 / 512 + sqldecay() * (_qpsk ? 2 : 1);
}

// The last samples of the audio kept, through channel ch afresh.
void viewpsk::replay_pass(int ch, int samples)
{
	CHANNEL &chn = channel[ch];
	chn.phaseacc = 0;
	chn.bitclk = 0;
	for (int k = 0; k < 16; k++) chn.syncbuf[k] = 0.0;
	chn.prevsymbol = cmplx(1.0, 0.0);
	chn.dcdshreg = chn.dcdshreg2 = 0;
	chn.shreg = chn.shreg2 = _pskr ? 1 : 0;
	chn.dcd = false;
	chn.symno = 0;
	chn.pend_from = 0;
	chn.pending.clear();
	chn.deciding = false;
	chn.quiet = 0;
	chn.acquire = 0;
	const int len = (int)hist.size();
	int n = std::min(samples, hist_n);
	int at = (hist_at - n + len) % len;
	while (n > 0) {
		const int k = std::min(n, len - at);
		demod(ch, &hist[at], k);
		at = (at + k) % len;
		n -= k;
	}
}

int viewpsk::rx_process(const double *buf, int len)
{
	if (nchannels != cfg.VIEWERchannels || lowfreq != base.LowFreqCutoff)
		init();

	// SimpleDigi: the audio kept for a channel that takes a station (take)
	const int hlen = (int)hist.size();
	for (int i = 0; i < len; i++) {
		hist[hist_at] = buf[i];
		if (++hist_at == hlen) hist_at = 0;
	}
	hist_n = std::min(hist_n + len, hlen);
	clock += len;

// process all channels
	for (int ch = 0; ch < nchannels; ch++) {
		if (channel[ch].frequency == NULLFREQ) continue;
		demod(ch, buf, len);
		channel[ch].seen_to = clock;
		channel[ch].seen_f = channel[ch].frequency;
	}

	findsignals();


	return 0;
}

// One channel's demodulator over some audio (rx_process, replay_pass).
void viewpsk::demod(int ch, const double *buf, int len)
{
	double sum;
	double ampsum;
	int idx;
	cmplx z, z2;

	// SimpleDigi: the NCO as a phasor turned a step every sample, not a cosine
	// and a sine of the phase: a channel that takes a station now runs over
	// seconds of audio at once (take), and those two were most of its work in
	// the slower modes. It is set from the phase at the start, and again
	// whenever the AFC moves the frequency; the phase is kept as before.
	double nf = channel[ch].frequency;
	double step = 2.0 * M_PI * nf / VPSKSAMPLERATE;
	cmplx turn(cos(step), sin(step));
	cmplx nco(cos(channel[ch].phaseacc), sin(channel[ch].phaseacc));
	{
		for (int ptr = 0; ptr < len; ptr++) {
// Mix with the internal NCO for each channel
			if (channel[ch].frequency != nf) {
				nf = channel[ch].frequency;
				step = 2.0 * M_PI * nf / VPSKSAMPLERATE;
				turn = cmplx(cos(step), sin(step));
				nco = cmplx(cos(channel[ch].phaseacc), sin(channel[ch].phaseacc));
			}
			z = buf[ptr] * nco;
			nco *= turn;
			channel[ch].phaseacc += step;
// filter & decimate
			if (channel[ch].fir1->run( z, z )) {
				channel[ch].fir2->run( z, z2 );
				idx = (int) channel[ch].bitclk;
				sum = 0.0;
				ampsum = 0.0;
				channel[ch].syncbuf[idx] = 0.8 * channel[ch].syncbuf[idx] + 0.2 * abs(z2);
				channel[ch].env[idx] = decayavg(channel[ch].env[idx], abs(z2), envdecay());

				double bitsteps = (symbollen >= 16 ? 16 : symbollen);
				int symsteps = (int) (bitsteps / 2);

				for (int i = 0; i < symsteps; i++) {
					sum += (channel[ch].syncbuf[i] - channel[ch].syncbuf[i+8]);
					ampsum += (channel[ch].syncbuf[i] + channel[ch].syncbuf[i+8]);
				}
				sum = (ampsum == 0 ? 0 : sum / ampsum);

				channel[ch].bitclk -= sum / 5.0;
				channel[ch].bitclk += 1;

				if (channel[ch].bitclk < 0) channel[ch].bitclk += bitsteps;
				if (channel[ch].bitclk >= bitsteps) {
					channel[ch].bitclk -= bitsteps;
					envelope(ch, (int)bitsteps);
					rx_symbol(ch, z2);
					afc(ch);
				}
			}
		}
	}
}

int viewpsk::get_freq(int n) 
{
	if (channel[n].dcd)
		return (int)channel[n].frequency;
	return NULLFREQ;
}
