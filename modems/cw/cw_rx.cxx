// ----------------------------------------------------------------------------
// cw_rx.cxx  --  the CW decoder's receive front end (see cw_rx.h)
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
#include "cw_rx.h"

#include <algorithm>
#include <cmath>

CwRx::CwRx() : pw((size_t)FRAMES * GRID, 0.0f)
{
	for (int i = 0; i < NHIST; i++) nbuf[i] = cmplx(0, 0);
	for (int i = 0; i < FRAME; i++) frame[i] = cmplx(0, 0);
	for (int g = 0; g < GRID; g++) {
		const double f = (g - STEPS) * STEP_HZ;
		for (int i = 0; i < FRAME; i++) {
			const double w = 0.5 - 0.5 * cos(2 * M_PI * (i + 0.5) / FRAME);   // Hann
			const double a = -2 * M_PI * f * i / OUT_RATE;
			twiddle[g][i] = cmplx(w * cos(a), w * sin(a));
		}
	}
}

CwRx::~CwRx()
{
	delete lp1;
	delete lp2;
}

void CwRx::init(double wide_hz, int fir_len)
{
	// lp1 reaches past the search and the width setting; at 256 taps it is
	// some 50 dB down from 230 Hz out, well inside the 675 Hz that folds back
	// into the search on the way to 800 samples a second.
	const double half = wide_hz / 2;
	double c1 = std::max(125.0, half + 25.0);
	if (c1 > 380) c1 = 380;
	delete lp1;
	lp1 = new C_FIR_filter();
	lp1->init_lowpass(256, DEC, c1 / RATE);

	// lp2 is the width setting, as sharp as its sharpness setting was at
	// 8 kHz (the same span of time). Not needed when lp1 is as narrow.
	delete lp2;
	lp2 = nullptr;
	if (half < c1 - 10) {
		int n = fir_len / DEC;
		if (n < 13) n = 13;
		lp2 = new C_FIR_filter();
		lp2->init_lowpass(n, 1, half / OUT_RATE);
	}
	dec = 0;
	clear_history();
}

void CwRx::set_narrow(int len)
{
	if (len < 1) len = 1;
	if (len > 400) len = 400;
	if (len == nlen) return;
	nlen = len;
	nresum();
}

void CwRx::nresum()
{
	nsum = cmplx(0, 0);
	for (int i = 1; i <= nlen; i++) nsum += nbuf[(npos - i + NHIST) % NHIST];
	nfresh = 0;
}

void CwRx::clear_history()
{
	pwhead = 0;
	pwcount = 0;
	fhop = 0;
}

bool CwRx::run(double in, double carrier, cmplx &wide, cmplx &narrow)
{
	// mixed down: the carrier to 0 Hz
	const cmplx z(in * cos(phase), -in * sin(phase));
	phase += 2 * M_PI * carrier / RATE;
	if (phase > 2 * M_PI) phase -= 2 * M_PI;

	cmplx w;
	if (!lp1 || !lp1->run(z, w)) return false;
	const cmplx base = w;
	if (lp2) lp2->run(base, w);
	wide = w;

	// the narrow filter: the average of the last nlen samples
	nsum += base - nbuf[(npos - nlen + NHIST) % NHIST];
	nbuf[npos] = base;
	if (++npos == NHIST) npos = 0;
	if (++nfresh >= 8192) nresum();   // the running sum's rounding, put right now and then
	narrow = nsum / (double)nlen;

	// the search's spectra
	frame[fpos] = base;
	if (++fpos == FRAME) fpos = 0;
	if (++fhop >= HOP) {
		fhop = 0;
		spectrum();
	}
	return true;
}

void CwRx::spectrum()
{
	float *row = &pw[(size_t)pwhead * GRID];
	for (int g = 0; g < GRID; g++) {
		cmplx s(0, 0);
		const cmplx *t = twiddle[g];
		for (int i = 0, k = fpos; i < FRAME; i++) {   // oldest first
			s += frame[k] * t[i];
			if (++k == FRAME) k = 0;
		}
		row[g] = (float)norm(s);
	}
	if (++pwhead == FRAMES) pwhead = 0;
	if (pwcount < FRAMES) pwcount++;
}

bool CwRx::search(double reach, double min_db, double min_s, double &offset_hz, double &db) const
{
	const int n = pwcount;
	if (n < min_s * OUT_RATE / HOP || n < 10) return false;

	// each step's loud frames (the top 30 %) and quiet ones (the bottom 30 %)
	const int k = std::max(1, n * 3 / 10);
	std::vector<float> col((size_t)n);
	double hi[GRID], lo[GRID];
	for (int g = 0; g < GRID; g++) {
		for (int i = 0; i < n; i++) col[(size_t)i] = pw[(size_t)i * GRID + g];
		std::sort(col.begin(), col.end());
		double a = 0, b = 0;
		for (int i = 0; i < k; i++) { a += col[(size_t)i]; b += col[(size_t)(n - 1 - i)]; }
		lo[g] = a / k;
		hi[g] = b / k;
	}
	// the window's noise: the middle of the steps' quiet frames
	std::vector<double> q(lo, lo + GRID);
	std::nth_element(q.begin(), q.begin() + GRID / 2, q.end());
	// (with no noise at all, as from a test file or a digital silence, the
	// floor is the loudest step's loud frames far down)
	double top = 0;
	for (int g = 0; g < GRID; g++) top = std::max(top, hi[g]);
	if (!(top > 0)) return false;
	const double floor = std::max(q[GRID / 2], top * 1e-6);

	const double need = pow(10.0, min_db / 10);
	const double keyed = pow(10.0, 6.0 / 10);   // its own quiet frames 6 dB under its loud ones
	int best = -1;
	for (int g = 0; g < GRID; g++) {
		if (fabs((g - STEPS) * STEP_HZ) > reach) continue;
		if (hi[g] < need * floor || hi[g] < keyed * lo[g]) continue;
		bool peak = true;
		for (int d = -2; d <= 2 && peak; d++)
			if (d && g + d >= 0 && g + d < GRID && hi[g + d] > hi[g]) peak = false;
		if (!peak) continue;
		if (best < 0 || abs(g - STEPS) < abs(best - STEPS)) best = g;
	}
	if (best < 0) return false;

	double off = 0;
	if (best > 0 && best < GRID - 1) {   // the top of a parabola through three steps, in dB
		const double a = 10 * log10(hi[best - 1]), b = 10 * log10(hi[best]), c = 10 * log10(hi[best + 1]);
		const double den = a - 2 * b + c;
		if (den < 0) off = 0.5 * (a - c) / den;
		if (off > 0.5) off = 0.5;
		if (off < -0.5) off = -0.5;
	}
	offset_hz = (best - STEPS + off) * STEP_HZ;
	db = 10 * log10(hi[best] / floor);
	return true;
}
