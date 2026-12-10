// ----------------------------------------------------------------------------
// psk_coherent.h  --  BPSK and PSK-R bits read against the station's carrier
//
// SimpleDigi (code review 2026-12-07, IQ#8; tests/sweep/coherent-bpsk.md).
// Used by the decoder (psk::rx_symbol) and by each channel of the signal
// browser (viewpsk::rx_symbol), so that both read a station the same way.
//
// This file is part of SimpleDigi, under the GNU General Public License,
// version 3 or later, as fldigi.
// ----------------------------------------------------------------------------

#ifndef PSK_COHERENT_H
#define PSK_COHERENT_H

#include <algorithm>
#include <cmath>

#include "complex.h"

// The receiver's tuning at each of its last 16 symbols. Its own tuning steps
// (the AFC, a search, a click) reach the symbols through the two filters,
// FIRLEN/2 samples each: about 2 symbols late at PSK31, 8 at PSK1000.
class psk_tuning_history {
public:
	void reset() { n = 0; }
	void push(double f)
	{
		hist[n++ & 15] = f;
		if (n == 1)
			for (int i = 1; i < 16; i++) hist[i] = f;
	}
	// The tuning the symbol coming out of the filters now went in with.
	double late(int symbollen, int firlen) const
	{
		int d = (int)(firlen / 2.0 / symbollen + firlen / 2.0 / std::min(symbollen, 16) + 0.5);
		return hist[(n - 1 - std::min(d, 15)) & 15];
	}
private:
	double hist[16] = {};
	unsigned n = 0;
};

// One carrier's reference. fldigi read each bit from the turn between two
// received symbols, so the noise of both is in every decision. Here each
// symbol is read against a reference: what the last symbol would have been
// without noise, the decided symbols averaged over about 0.08 s (at most 8
// symbols; each turned back by its decided 0 or 180 degrees) and carried
// forward by the carrier's turn per symbol. With a near noise-free reference
// a decision has about one symbol's noise, as a coherent receiver's does: 0.7
// to 1 dB better at 50 % copy. A wrong decision flips the reference, so errors
// come in pairs, as with coherent detection of a differential code.
//
// Longer averages gained nothing in white noise (the reference's own noise is
// small by 8 symbols) and lost in fading and at the higher bauds, where the
// carrier's turn must then be known ever more finely.
class psk_coherent {
public:
	static constexpr double TAU = 0.08;	// seconds
	static constexpr double NMAX = 8.0;	// symbols

	void reset()
	{
		ref = rotz = cmplx(0.0, 0.0);
		rot = spow = dmag = freq = 0.0;
		nsym = 0;
	}

	// symbol and prev: this symbol and the last, as the filters give them;
	// f: the tuning this symbol saw (psk_tuning_history::late), in Hz; T: the
	// symbol's length in seconds. Returns the symbol's phase from the
	// predicted last symbol, 0 to 2 pi, in place of the symbol-to-symbol
	// phase.
	double phase(cmplx symbol, cmplx prev, double f, double T)
	{
		const double twopi = 2.0 * M_PI;
		double g = std::min(0.5, std::max(1.0 - exp(-T / TAU), 1.0 / NMAX));

		// A step in the tuning turns the carrier that much more each symbol
		// from now. A step of more than a quarter of the baud is a new
		// station: start again.
		double dfreq = f - freq;
		freq = f;
		if (fabs(dfreq) > 0.25 / T) ref = cmplx(0.0, 0.0);
		double turn = twopi * dfreq * T;

		// The symbol-to-symbol phasor, squared to take away the 0 or 180
		// degrees sent, and kept at the size of a phasor: its average is a
		// turn per symbol that needs no decisions.
		cmplx d = symbol * conj(prev);
		cmplx d2 = d * d / (abs(d) + 1e-300);
		double ph = arg(d);

		// A station starting, or coming back from a deep fade, makes symbols
		// far bigger than a reference built from what came before (on noise
		// its size is about sqrt(g/2) of a symbol's): start that again too.
		// The turn is kept.
		spow += std::min(0.5, 4.0 * g) * (norm(symbol) - spow);
		bool start = norm(ref) == 0.0;
		if (start || (nsym > 4 && spow > 9.0 * norm(ref))) {
			ref = symbol;
			spow = norm(symbol);
			nsym = 1;
			if (start) {
				rotz = d2;
				dmag = abs(d);
				rot = 0.0;
			}
			return ph < 0 ? ph + twopi : ph;	// fldigi's reading
		}

		// From a new start the averages take the symbols so far equally,
		// until there are as many as they hold. The decision-free turn is
		// averaged four times longer than the reference.
		int k = ++nsym;
		double gc = std::max(g, 1.0 / k);
		double gf = std::max(g / 4.0, 1.0 / k);
		rotz *= cmplx(cos(2 * turn), sin(2 * turn));
		rotz = (1.0 - gf) * rotz + gf * d2;
		dmag = (1.0 - gf) * dmag + gf * abs(d);
		double free_rot = arg(rotz) / 2.0;
		// How steady that turn is: near 1 on a clear station, near 0 on noise.
		double steady = dmag > 0 ? abs(rotz) / dmag : 0.0;

		// The turn used is a loop's: the reference's phase error moves it by
		// g^2 of it each symbol (far less noisy than the decision-free turn,
		// which would need longer than a fade lasts to be as fine), and it is
		// pulled toward the decision-free turn by g times steady^2: on noise
		// hardly at all, on a station enough to bring it in from a wrong
		// start, which the loop alone would take far too long to leave. A
		// clear station turning further off than the loop can hold (2g) is
		// taken at its turn at once.
		rot += turn;
		double w = free_rot - rot;
		while (w > M_PI_2) w -= M_PI;
		while (w < -M_PI_2) w += M_PI;
		if (k > 8 && fabs(w) > 2.0 * g && steady > 3.0 / sqrt(std::min((double)k, 2.0 / gf)))
			rot = free_rot;
		else
			rot += g * steady * steady * w;

		cmplx pred = ref * cmplx(cos(rot), sin(rot));
		cmplx z = symbol * conj(pred);
		bool flip = z.real() < 0;
		cmplx sa = flip ? -symbol : symbol;	// the symbol with what was sent taken away
		rot = std::min(M_PI_2, std::max(-M_PI_2, rot + g * g * arg(sa * conj(pred))));
		cmplx c = (1.0 - gc) * pred + gc * sa;
		ref = flip ? -c : c;
		ph = arg(z);
		return ph < 0 ? ph + twopi : ph;
	}

private:
	cmplx ref;			// what the last symbol would have been without noise
	cmplx rotz;			// the turn per symbol, doubled, as a phasor (decision-free)
	double rot = 0;		// the turn per symbol used (radians)
	double spow = 0;	// the mean power of the symbols
	double dmag = 0;	// the mean size of the symbol-to-symbol phasor
	double freq = 0;	// the tuning the last symbol saw
	int nsym = 0;		// symbols since it started
};

#endif
