// ----------------------------------------------------------------------------
// mfsk_search.h  --  where an MFSK station's tones are, near where the
// decoder was tuned
//
// This file is part of SimpleDigi. It is new code (code review 2026-12-07,
// stage 9 item 4, IQ#13), not fldigi's.
//
// SimpleDigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// SimpleDigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------
//
// Why: fldigi's MFSK decoder reads a station only when it is tuned within
// about a quarter of the gap between two tones (4 Hz in MFSK16, 1 Hz in
// MFSK4), and its AFC pulls in only from there. A whole tone off, every
// symbol reads as its neighbour and nothing prints.
//
// How: every symbol, the spectrum of that symbol's audio at an eighth of a
// tone's steps, across the mode's width plus the reach either side of
// where the operator tuned (the anchor). The spectra of the last 128
// symbols are kept. MFSK uses all its tones about equally, so averaged
// they show the mode's comb: N tones a tone apart. The comb is laid across
// the average at every step within the reach; a placement scores the power
// on its N tones less the power one tone outside each end (without that,
// a comb one tone off takes N-1 of the N tones and scores nearly as well).
// The best placement is taken when
// - its tones stand clearly above the noise (the median of the spectrum
//   away from it), and
// - it beats its rivals (the combs whole tones away, and any other peak of
//   the score) by more than noise alone would make their difference wander. A comb a
//   whole tone off differs from the right one only at its two ends: the
//   right one has its end tone above the noise where the other has its
//   guard. So that is what it takes, and it is what makes a weak station
//   slow to find: each tone is sent only one symbol in N. An idle station
//   (one tone) or a steady carrier fits many placements equally and is
//   never taken;
// - and by most of a tone's power: the comb a tone off differs from the
//   right one by about two of its mean tones. On a strong signal noise is
//   no yardstick: any small leak passes for certain;
// - the comb looks in use: its end tones, and three quarters of its tones,
//   at least a quarter as strong as its strong ones.
#ifndef MFSK_SEARCH_H
#define MFSK_SEARCH_H

#include <vector>

#include "complex.h"

class MfskSearch {
public:
	enum { STEPS_PER_TONE = 8, FRAMES = 128, MIN_FRAMES = 16 };

	// rate: samples a second; symlen: samples a symbol; tones: how many;
	// reach_hz: how far from the anchor the station's middle may be.
	void init(double rate, int symlen, int tones, double reach_hz);

	// One sample of the decoder's mixed signal (audio frequency F at
	// F - shift, the shift given with frame()).
	void put(const cmplx &z);
	// A symbol has ended: the spectrum of the last symbol's samples, around
	// the anchor (audio Hz). A new anchor forgets the spectra kept.
	void frame(double anchor, double shift);
	// Forget the spectra kept.
	void clear();

	struct found {
		double off;     // the station's middle, Hz from the anchor
		double detect;  // how far its tones stand above the noise (sigmas)
		double margin;  // how far it beats the next best placement (sigmas)
		double lead;    // the same in mean tones (a whole comb: about 2)
		double spread;  // its weakest end or quarter of tones over its strong ones
		int    frames;  // spectra it was found in
	};
	// The best placement, whether or not it passes (f.detect, f.margin say).
	bool best(found &f) const;
	// The best placement, if it passes both tests.
	bool find(found &f) const;

	double reach() const { return reach_steps * step; }
	double tone_hz() const { return step * STEPS_PER_TONE; }

	static constexpr double DETECT = 6.0;   // sigmas
	static constexpr double MARGIN = 3.0;
	static constexpr double SPREAD = 0.25;
	static constexpr double LEAD = 0.8;

private:
	double rate = 8000, step = 1, anchor = 0;
	int symlen = 0, tones = 0, reach_steps = 0, half = 0, grid = 0;
	std::vector<cmplx> ring;       // the last symbol's samples
	int ringpos = 0;
	std::vector<float> spectra;    // FRAMES x grid
	int next = 0, count = 0;
	bool have_anchor = false;
};

#endif
