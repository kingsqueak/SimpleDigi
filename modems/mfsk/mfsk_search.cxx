// ----------------------------------------------------------------------------
// mfsk_search.cxx  --  where an MFSK station's tones are (see mfsk_search.h)
//
// This file is part of SimpleDigi. It is new code, not fldigi's.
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
#include "mfsk_search.h"

#include <algorithm>
#include <cmath>

void MfskSearch::init(double rate_, int symlen_, int tones_, double reach_hz)
{
	rate = rate_;
	symlen = symlen_;
	tones = tones_;
	step = rate / symlen / STEPS_PER_TONE;
	reach_steps = std::max(1, (int)floor(reach_hz / step + 0.5));
	// the comb's outer tones are 4 (tones - 1) steps from its middle; one
	// tone more for the guards
	half = reach_steps + (STEPS_PER_TONE / 2) * (tones - 1) + STEPS_PER_TONE;
	grid = 2 * half + 1;
	ring.assign(symlen, cmplx(0, 0));
	ringpos = 0;
	spectra.assign((size_t)FRAMES * grid, 0.0f);
	clear();
	have_anchor = false;
}

void MfskSearch::clear()
{
	next = 0;
	count = 0;
}

void MfskSearch::put(const cmplx &z)
{
	if (symlen <= 0) return;
	ring[ringpos] = z;
	if (++ringpos == symlen) ringpos = 0;
}

void MfskSearch::frame(double anchor_, double shift)
{
	if (symlen <= 0) return;
	if (!have_anchor || fabs(anchor_ - anchor) > 1e-6) {
		clear();
		anchor = anchor_;
		have_anchor = true;
	}
	float *out = &spectra[(size_t)next * grid];
	const double scale = 1.0 / symlen;
	for (int g = 0; g < grid; g++) {
		// the frequency in the mixed signal; sum x[t] w^t by Horner's rule,
		// newest sample first (ring[ringpos] is the oldest)
		const double f = anchor + (g - half) * step - shift;
		const double a = -2 * M_PI * f / rate;
		const double wr = cos(a), wi = sin(a);
		double ar = 0, ai = 0;
		for (int t = symlen - 1; t >= 0; t--) {
			int i = ringpos + t;
			if (i >= symlen) i -= symlen;
			const double nr = ar * wr - ai * wi + ring[i].real();
			const double ni = ar * wi + ai * wr + ring[i].imag();
			ar = nr;
			ai = ni;
		}
		out[g] = (float)((ar * ar + ai * ai) * scale);
	}
	if (++next == FRAMES) next = 0;
	count++;
}

bool MfskSearch::best(found &f) const
{
	const int nf = std::min(count, (int)FRAMES);
	if (nf < MIN_FRAMES || grid <= 0) return false;

	// each point's mean over the spectra kept
	std::vector<double> mean(grid, 0.0);
	for (int k = 0; k < nf; k++) {
		const float *s = &spectra[(size_t)k * grid];
		for (int g = 0; g < grid; g++) mean[g] += s[g];
	}
	for (int g = 0; g < grid; g++) mean[g] /= nf;

	// A steady carrier is left out: it is there in every symbol, where an
	// MFSK tone is missing from most. A point whose quietest tenth of the
	// symbols (less what noise alone puts there) is most of its mean holds
	// one; it and a tone either side (its skirts) are marked. A comb's tone
	// on a marked point counts as the comb's mean tone, a guard there as
	// the noise. Left in, a carrier as strong as the station is 16 (MFSK4:
	// 32) of its tones on one point, and the best comb was the one with a
	// tone on it (2026-12-09: MFSK4 copied 59 % of a clean signal). Taken
	// off each point instead, it pulled the reading 3 to 5 Hz away from the
	// carrier (MFSK16, MFSK22). As fldigi's decoder does with a steady tone.
	std::vector<char> marked(grid, 0);
	double noise_mean;
	{
		std::vector<float> all, col(nf);
		all.reserve((size_t)nf * ((grid + 3) / 4));
		for (int k = 0; k < nf; k++)
			for (int g = 0; g < grid; g += 4) all.push_back(spectra[(size_t)k * grid + g]);
		std::nth_element(all.begin(), all.begin() + all.size() / 2, all.end());
		noise_mean = std::max((double)all[all.size() / 2] / M_LN2, 1e-30);
		const int q = nf / 10;
		std::vector<char> steady(grid, 0);
		for (int g = 0; g < grid; g++) {
			for (int k = 0; k < nf; k++) col[k] = spectra[(size_t)k * grid + g];
			std::nth_element(col.begin(), col.begin() + q, col.end());
			// (noise alone: its quietest tenth is 0.105 of its mean)
			const double low = col[q] - 0.105 * noise_mean;
			steady[g] = low > noise_mean && low > 0.5 * mean[g];
		}
		for (int g = 0; g < grid; g++)
			if (steady[g])
				for (int d = -STEPS_PER_TONE; d <= STEPS_PER_TONE; d++)
					if (g + d >= 0 && g + d < grid) marked[g + d] = 1;
	}

	const int edge = (STEPS_PER_TONE / 2) * (tones - 1);   // middle to outer tone
	const int nplace = 2 * reach_steps + 1;
	std::vector<double> score(nplace);
	auto comb = [&](int p) {   // p: placement, steps from the anchor
		const int c = half + p;
		double sum = 0;
		int n = 0;
		for (int k = 0; k < tones; k++) {
			const int g = c - edge + k * STEPS_PER_TONE;
			if (!marked[g]) { sum += mean[g]; n++; }
		}
		// half its tones under carriers: no comb at all
		return 2 * n >= tones ? sum * tones / n : -1e300;
	};
	auto at = [&](int g) { return marked[g] ? noise_mean : mean[g]; };
	auto guards = [&](int p) {
		const int c = half + p;
		return at(c - edge - STEPS_PER_TONE) + at(c + edge + STEPS_PER_TONE);
	};
	int bi = 0;
	for (int i = 0; i < nplace; i++) {
		const int p = i - reach_steps;
		score[i] = comb(p) - guards(p);
		if (score[i] > score[bi]) bi = i;
	}
	const int bp = bi - reach_steps;

	// the noise: from the comb's own tones and guards, symbol by symbol.
	// Each tone is sent one symbol in N (in MFSK31 one in 8), so the median
	// of their powers is the noise's median, a little high: ln 2 of its
	// mean. Not the spectrum beside the comb: near the ends of the audio
	// the sound card, the radio's filter and the decoder's own Hilbert
	// filter make it quieter than the noise on the comb (MFSK128 found
	// stations in noise alone that way, 2026-12-09).
	std::vector<float> on_comb;
	on_comb.reserve((size_t)nf * (tones + 2));
	for (int k = 0; k < nf; k++) {
		const float *s = &spectra[(size_t)k * grid + half + bp - edge];
		for (int t = -1; t <= tones; t++) on_comb.push_back(s[t * STEPS_PER_TONE]);
	}
	std::nth_element(on_comb.begin(), on_comb.begin() + on_comb.size() / 2, on_comb.end());
	const double noise = std::max((double)on_comb[on_comb.size() / 2] / M_LN2, 1e-30);
	// noise alone: each point's mean over nf spectra has a spread of
	// noise / sqrt(nf), and the comb's mean tone that over sqrt(tones)
	f.detect = (comb(bp) / tones - noise) / (noise / sqrt((double)tones * nf));

	// It must look like the whole comb in use: its end tones and three
	// quarters of the others at least a quarter as strong as the strong
	// ones. MFSK64L and MFSK128L fill their long interleavers with zeros,
	// so a short text is mostly the lowest tone and a few others; with the
	// top tone unused a comb a tone lower fits as well, and leakage from the
	// lowest one tipped it there (2026-12-09).
	{
		std::vector<double> ex(tones);
		for (int k = 0; k < tones; k++) {
			const int g = half + bp - edge + k * STEPS_PER_TONE;
			ex[k] = (marked[g] ? comb(bp) / tones : mean[g]) - noise;
		}
		std::vector<double> sorted(ex);
		std::sort(sorted.begin(), sorted.end());
		const double ref = sorted[(3 * tones) / 4];
		f.spread = ref > 0 ? std::min(sorted[tones / 4], std::min(ex[0], ex[tones - 1])) / ref : 0;
	}

	// against its rivals: the combs a whole number of tones away (a tone off
	// takes all but one of its tones), and any other peak of the score
	// three quarters of a tone or more away (another station). Not the
	// slopes of its own peak: there the comb takes most of each tone too
	// (four fifths a quarter tone off), and those points move with its own,
	// so noise alone hardly parts them; counted as rivals, they held MFSK8
	// back at -12 dB long after it was plain where the station was
	// (2026-12-09).
	std::vector<double> w(grid, 0.0);
	auto weigh = [&](int p, double sign) {
		const int c = half + p;
		for (int k = 0; k < tones; k++) w[c - edge + k * STEPS_PER_TONE] += sign;
		w[c - edge - STEPS_PER_TONE] -= sign;
		w[c + edge + STEPS_PER_TONE] -= sign;
	};
	double margin = 1e9, lead = 1e9;
	const double tone_ex = comb(bp) / tones - noise;   // the mean tone, over the noise
	for (int i = 0; i < nplace; i++) {
		const int p = i - reach_steps;
		if (abs(p - bp) < 3 * STEPS_PER_TONE / 4) continue;
		const bool whole = (p - bp) % STEPS_PER_TONE == 0;
		const bool peak = (i == 0 || score[i] >= score[i - 1]) && (i == nplace - 1 || score[i] >= score[i + 1]);
		if (!whole && !peak) continue;
		weigh(bp, 1);
		weigh(p, -1);
		double v = 0;
		const int lo = half + std::min(p, bp) - edge - STEPS_PER_TONE;
		const int hi = half + std::max(p, bp) + edge + STEPS_PER_TONE;
		for (int g = lo; g <= hi; g++) {
			v += w[g] * w[g];
			w[g] = 0;
		}
		const double z = (score[bi] - score[i]) / (noise * sqrt(v / nf));
		margin = std::min(margin, z);
		lead = std::min(lead, tone_ex > 0 ? (score[bi] - score[i]) / tone_ex : 0.0);
	}
	f.margin = margin;
	f.lead = lead;

	// between the steps: the peak of a parabola through the best three
	double d = 0;
	if (bi > 0 && bi < nplace - 1) {
		const double a = score[bi - 1], b = score[bi], c = score[bi + 1];
		const double den = a - 2 * b + c;
		if (den < 0) d = std::max(-0.5, std::min(0.5, 0.5 * (a - c) / den));
	}
	f.off = (bp + d) * step;
	f.frames = nf;
	return true;
}

bool MfskSearch::find(found &f) const
{
	return best(f) && f.detect >= DETECT && f.margin >= MARGIN && f.spread >= SPREAD && f.lead >= LEAD;
}
