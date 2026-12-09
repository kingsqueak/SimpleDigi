// rtty_framer.cxx -- RTTY characters found by their whole frame (see
// rtty_framer.h)
#include "rtty_framer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

void RttyFramer::setup(double sr, double baud, int databits, double stopbits)
{
	h = sr / (baud * K);
	nd = std::max(1, std::min(databits, 9));
	S = std::max(K, (int)std::lround(stopbits * K));
	Smin = K - 1;
	iStart = 0;
	iData = iStart + K;
	iStop = iData + 2 * nd * K;
	iIdle = iStop + S;
	N = iIdle + 1;
	// Half a frame after the stop bit starts: the stop bit and the next
	// character's start and first bits say whether this one was placed
	// right. (A whole frame, or a third, measured the same.)
	D = ((1 + nd) * K + S) / 2;
	R = D + (1 + nd) * K + S + 4;
	// The bit's middle counts most: the mark and space filters (raised
	// cosine, fftfilt::rtty_filter) smear each bit into its neighbours.
	for (int k = 0; k < K; k++) {
		double s = std::sin(M_PI * (k + 0.5) / K);
		w[k] = s * s;
	}
	metric.assign(N, 0.0);
	nmetric.assign(N, 0.0);
	from.assign((size_t)R * N, 0);
	dms.assign(R, cmplx());
	dss.assign(R, cmplx());
	reset();
}

void RttyFramer::reset()
{
	std::fill(metric.begin(), metric.end(), 0.0);
	std::fill(from.begin(), from.end(), 0);
	pos = 0;
	next = 0;
	prevx = 0;
	t = 0;
	have_ = false;
}

bool RttyFramer::push(double x, cmplx dm, cmplx ds)
{
	have_ = false;
	pos += 1;
	while (pos >= next) {
		// the level at the step's place, between this sample and the last
		double f = next - (pos - 1);
		step(prevx + f * (x - prevx), dm, ds);
		next += h;
	}
	prevx = x;
	return have_;
}

void RttyFramer::step(double x, cmplx dm, cmplx ds)
{
	const int r = (int)(t % R);
	dms[r] = dm;
	dss[r] = ds;
	short *fr = &from[(size_t)r * N];
	const double *m = metric.data();
	double *nm = nmetric.data();
	const double wbar = 0.5;   // the mean of w[]

	// start bit: after idle mark, or after a stop bit at least Smin long
	{
		int bi = iIdle;
		double bv = m[iIdle];
		for (int j = Smin - 1; j < S; j++)
			if (m[iStop + j] > bv) { bv = m[iStop + j]; bi = iStop + j; }
		nm[iStart] = bv - w[0] * x;
		fr[iStart] = (short)bi;
		for (int k = 1; k < K; k++) {
			nm[iStart + k] = m[iStart + k - 1] - w[k] * x;
			fr[iStart + k] = (short)(iStart + k - 1);
		}
	}
	// data bits, each mark (v 1) or space (v 0)
	for (int b = 0; b < nd; b++) {
		int p;
		if (b == 0) p = iStart + K - 1;
		else {
			int p0 = iData + (2 * (b - 1)) * K + K - 1, p1 = p0 + K;
			p = m[p1] > m[p0] ? p1 : p0;
		}
		for (int v = 0; v < 2; v++) {
			const int base = iData + (2 * b + v) * K;
			const double e = v ? x : -x;
			nm[base] = m[p] + w[0] * e;
			fr[base] = (short)p;
			for (int k = 1; k < K; k++) {
				nm[base + k] = m[base + k - 1] + w[k] * e;
				fr[base + k] = (short)(base + k - 1);
			}
		}
	}
	// stop bit
	{
		int p0 = iData + (2 * (nd - 1)) * K + K - 1, p1 = p0 + K;
		int p = m[p1] > m[p0] ? p1 : p0;
		nm[iStop] = m[p] + w[0] * x;
		fr[iStop] = (short)p;
		for (int j = 1; j < S; j++) {
			nm[iStop + j] = m[iStop + j - 1] + (j < K ? w[j] : wbar) * x;
			fr[iStop + j] = (short)(iStop + j - 1);
		}
	}
	// idle mark
	if (m[iStop + S - 1] > m[iIdle]) { nm[iIdle] = m[iStop + S - 1]; fr[iIdle] = (short)(iStop + S - 1); }
	else { nm[iIdle] = m[iIdle]; fr[iIdle] = (short)iIdle; }
	nm[iIdle] += wbar * x;

	int best = 0;
	for (int i = 1; i < N; i++) if (nm[i] > nm[best]) best = i;
	const double top = nm[best];
	for (int i = 0; i < N; i++) nm[i] -= top;
	metric.swap(nmetric);
	t++;

	// The best path's state D steps back: a stop bit's first step there
	// is a character decided.
	if (t <= (long long)R) return;
	long long u = t - 1;           // the step `s` is the state of
	int s = best;
	for (int i = 0; i < D; i++) { s = from[(size_t)(u % R) * N + s]; u--; }
	if (s != iStop) return;
	const long long ustop = u;
	// back through the data bits: each one's value is in its states
	unsigned d = 0;
	for (int i = 0; i < nd * K; i++) {
		s = from[(size_t)(u % R) * N + s];
		u--;
		const int b = (s - iData) / (2 * K), v = ((s - iData) / K) & 1;
		if (v) d |= 1u << b;
	}
	afc_mark_ = afc_space_ = cmplx();
	for (int k = K / 4; k < K - K / 4; k++) {
		const int rr = (int)((ustop + k) % R);
		afc_mark_ += dms[rr];
		afc_space_ += dss[rr];
	}
	data_ = d;
	have_ = true;
}
