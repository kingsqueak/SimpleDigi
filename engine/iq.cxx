// iq.cxx -- see iq.h.
#include "iq.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace iq {

namespace {

const double PI = 3.14159265358979323846;

// The zeroth-order modified Bessel function, for the Kaiser window.
double bessel_i0(double x)
{
	double sum = 1, term = 1;
	for (int k = 1; k < 60 && term > 1e-12 * sum; k++) {
		const double h = x / (2 * k);
		term *= h * h;
		sum += term;
	}
	return sum;
}

// Windowed-sinc low-pass, gain 1 at 0 Hz. cutoff in cycles a sample (-6 dB
// there). Kaiser window, beta 10 (code review 2026-12-07, IQ#17): about
// 100 dB down past the transition, which is (A - 8) / (14.36 (len - 1)) of
// the rate wide, about 92 / 14.36 / (len - 1). The Blackman window used
// before gave 75 dB over a transition only 15 % narrower.
std::vector<float> lowpass(int len, double cutoff)
{
	const double beta = 10.0, i0b = bessel_i0(beta);
	std::vector<double> h((size_t)len);
	double sum = 0;
	for (int i = 0; i < len; i++) {
		double m = i - (len - 1) / 2.0;
		double s = m == 0 ? 2 * cutoff : sin(2 * PI * cutoff * m) / (PI * m);
		const double r = len > 1 ? 2.0 * i / (len - 1) - 1 : 0;
		double w = bessel_i0(beta * sqrt(std::max(0.0, 1 - r * r))) / i0b;
		h[(size_t)i] = s * w;
		sum += h[(size_t)i];
	}
	std::vector<float> out((size_t)len);
	for (int i = 0; i < len; i++) out[(size_t)i] = (float)(h[(size_t)i] / sum);
	return out;
}

// The last taps.size() complex samples are kept twice in hist, so that the
// newest window is always one straight run: hist[2 * at ...], oldest first.
inline void push(std::vector<float> &hist, size_t len, size_t &at, float i, float q)
{
	hist[2 * at] = hist[2 * (at + len)] = i;
	hist[2 * at + 1] = hist[2 * (at + len) + 1] = q;
	at = (at + 1) % len;
}
inline void fir(const std::vector<float> &taps, const std::vector<float> &hist, size_t at, double &yi, double &yq)
{
	const float *h = &hist[2 * at];
	double si = 0, sq = 0;
	for (size_t k = 0; k < taps.size(); k++) { si += taps[k] * h[2 * k]; sq += taps[k] * h[2 * k + 1]; }
	yi = si; yq = sq;
}

} // namespace

// ---- noise blanker ----------------------------------------------------------

void IqBlanker::set_rate(int rate)
{
	if (rate <= 0) { in_rate = 0; len = 0; ring.clear(); gate.clear(); return; }
	in_rate = rate;
	auto us = [rate](double u, size_t least) { return std::max(least, (size_t)lround(u * 1e-6 * rate)); };
	adv = us(ADV_US, 2);
	hang = us(HANG_US, 2);
	ramp = us(RAMP_US, 1);
	maxw = us(MAX_US, 4);
	len = maxw + adv + hang + 2 * ramp + 2;
	a = rate > 0 ? 1.0 / (AVG_MS * 1e-3 * rate) : 0;
	reset();
}

void IqBlanker::reset()
{
	ring.assign(2 * len, 0.f);
	gate.assign(len, 1.f);
	t = 0;
	avg = 0;
	n_avg = 0;
	in_run = run_long = false;
	run_start = last_over = 0;
	n_blanked = n_seen = 0;
}

// Samples from to to (absolute numbers) blanked, with the fades either side;
// only those still in the delay line (the newest is t - 1).
void IqBlanker::mark(unsigned long long from, unsigned long long to)
{
	const unsigned long long oldest = t > len ? t - len : 0;
	const unsigned long long lo = from > ramp ? from - ramp : 0, hi = std::min(to + ramp, t - 1);
	for (unsigned long long k = std::max(lo, oldest); k <= hi; k++) {
		double g = 0;
		if (k < from) g = 0.5 - 0.5 * cos(PI * (double)(from - k) / (double)(ramp + 1));
		else if (k > to) g = 0.5 - 0.5 * cos(PI * (double)(k - to) / (double)(ramp + 1));
		float &x = gate[(size_t)(k % len)];
		if ((float)g < x) x = (float)g;
	}
}

void IqBlanker::process(float *iq, size_t n)
{
	if (!len) return;
	for (size_t i = 0; i < n; i++) {
		const size_t slot = (size_t)(t % len);
		// Out: the sample taken len ago, with its gain; the average from the
		// ones not blanked.
		const float oi = ring[2 * slot], oq = ring[2 * slot + 1], g = gate[slot];
		if (t >= len) {
			n_seen++;
			if (g < 1.f) n_blanked++;
			else {
				n_avg++;
				avg += std::max(a, 1.0 / (double)n_avg) * ((double)oi * oi + (double)oq * oq - avg);
			}
		}
		// In: this sample.
		const float xi = iq[2 * i], xq = iq[2 * i + 1];
		ring[2 * slot] = xi;
		ring[2 * slot + 1] = xq;
		gate[slot] = 1.f;
		iq[2 * i] = oi * g;
		iq[2 * i + 1] = oq * g;
		const double p = (double)xi * xi + (double)xq * xq;
		const unsigned long long now = t++;
		if (p > thr * avg) {
			if (!in_run) { in_run = true; run_long = false; run_start = now; }
			last_over = now;
			if (now - run_start + 1 > maxw) run_long = true;
		} else if (in_run && now - last_over >= hang + ramp) {
			// over: blanked to last_over + hang, faded in up to this sample
			in_run = false;
			if (!run_long && (double)n_avg * a >= 0.25) mark(run_start > adv ? run_start - adv : 0, last_over + hang);
		}
	}
}

// ---- decimator -------------------------------------------------------------

bool IqDecimator::set_rate(int rate)
{
	if (rate == in_rate && factor) return true;
	if (rate < 48000 || rate > MAX_RATE || rate % RATE != 0) { in_rate = factor = 0; return false; }
	in_rate = rate;
	factor = rate / RATE;
	// Flat (within 0.001 dB) to 5 kHz and about 100 dB down from 11.5 kHz,
	// the lowest frequency that would fold back into the window (16 kHz -
	// 4.5 kHz): -6 dB at 8.25 kHz, half way. The transition is the same
	// 6.5 kHz at every rate, since the taps grow with the rate.
	taps = lowpass(16 * factor + 1, 8250.0 / rate);
	reset();
	set_shift(shift_hz);
	return true;
}

void IqDecimator::set_shift(double hz)
{
	shift_hz = hz;
	const double w = in_rate ? -2 * PI * hz / in_rate : 0;
	step_r = cos(w);
	step_i = sin(w);
}

void IqDecimator::reset()
{
	hist.assign(4 * taps.size(), 0.f);
	at = 0;
	phase = 0;
}

void IqDecimator::process(const float *in, size_t n, std::vector<float> &out)
{
	if (!factor) return;
	const size_t len = taps.size();
	const bool mix = shift_hz != 0;
	for (size_t i = 0; i < n; i++) {
		if (mix) {
			// The window's centre down to 0 Hz.
			const double xi = in[2 * i], xq = in[2 * i + 1];
			push(hist, len, at, (float)(xi * nco_r - xq * nco_i), (float)(xi * nco_i + xq * nco_r));
			const double r = nco_r * step_r - nco_i * step_i;
			nco_i = nco_r * step_i + nco_i * step_r;
			nco_r = r;
		} else {
			push(hist, len, at, in[2 * i], in[2 * i + 1]);
		}
		if (++phase < factor) continue;
		phase = 0;
		double yi, yq;
		fir(taps, hist, at, yi, yq);
		out.push_back((float)yi);
		out.push_back((float)yq);
	}
	if (mix) {   // keep the oscillator's magnitude at 1
		const double g = 1.0 / sqrt(nco_r * nco_r + nco_i * nco_i);
		nco_r *= g;
		nco_i *= g;
	}
}

// ---- spectrum of the window ------------------------------------------------

IqSpectrum::IqSpectrum()
{
	window.resize(FFT);
	double sum = 0;
	for (int i = 0; i < FFT; i++) {
		window[(size_t)i] = 0.42 - 0.5 * cos(2 * PI * i / (FFT - 1)) + 0.08 * cos(4 * PI * i / (FFT - 1));
		sum += window[(size_t)i];
	}
	norm = 1.0 / (sum * sum);   // a complex sine of magnitude 1 reads 0 dBFS
	reset();
}

void IqSpectrum::reset()
{
	ring.assign(2 * FFT, 0.f);
	pos = since = filled = 0;
}

size_t IqSpectrum::feed(const float *in, size_t n, bool &row_ready)
{
	row_ready = false;
	for (size_t i = 0; i < n; i++) {
		ring[2 * pos] = in[2 * i];
		ring[2 * pos + 1] = in[2 * i + 1];
		pos = (pos + 1) % FFT;
		if (filled < FFT) filled++;
		if (++since >= HOP) { since = 0; row_ready = true; return i + 1; }
	}
	return n;
}

void IqSpectrum::row(std::vector<unsigned char> &out) const
{
	std::vector<double> buf(2 * FFT);
	for (size_t k = 0; k < FFT; k++) {
		size_t j = (pos + k) % FFT;   // oldest first
		buf[2 * k] = ring[2 * j] * window[k];
		buf[2 * k + 1] = ring[2 * j + 1] * window[k];
	}
	fft(buf.data(), FFT);
	std::vector<double> p(SPAN_HZ, 0.0);
	const double hz = (double)RATE / FFT;
	for (size_t j = 0; j < FFT; j++) {
		double f = (j < FFT / 2 ? (double)j : (double)j - FFT) * hz;
		if (f < -HALF_SPAN_HZ || f >= HALF_SPAN_HZ) continue;
		size_t k = (size_t)floor(f + HALF_SPAN_HZ);
		if (k >= (size_t)SPAN_HZ) continue;
		double v = (buf[2 * j] * buf[2 * j] + buf[2 * j + 1] * buf[2 * j + 1]) * norm;
		if (v > p[k]) p[k] = v;
	}
	out.resize(SPAN_HZ);
	for (size_t k = 0; k < (size_t)SPAN_HZ; k++) {
		int v = p[k] > 0 ? (int)lround(255.0 + 2.0 * (10.0 * log10(p[k]) - REF_DB)) : 0;
		out[k] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
	}
}

// ---- the noise across the window ------------------------------------------

IqNoise::IqNoise() : window(simpledigi::NoiseFloor::window(LEN)), buf(2 * LEN)
{
	for (double w : window) wsum2 += w * w;
	acc.reserve(2 * LEN);
}

void IqNoise::reset()
{
	acc.clear();
	floor.reset();
}

void IqNoise::feed(const float *in, size_t n)
{
	const int k_max = LIMIT_HZ * LEN / RATE;   // 281 bins each side
	for (size_t i = 0; i < n; i++) {
		acc.push_back(in[2 * i]);
		acc.push_back(in[2 * i + 1]);
		if (acc.size() < 2 * (size_t)LEN) continue;
		for (size_t j = 0; j < (size_t)LEN; j++) {
			buf[2 * j] = acc[2 * j] * window[j];
			buf[2 * j + 1] = acc[2 * j + 1] * window[j];
		}
		acc.clear();
		fft(buf.data(), LEN);
		row.clear();
		for (int k = -k_max; k <= k_max; k++) {
			const size_t j = (size_t)(k < 0 ? k + LEN : k);
			row.push_back(buf[2 * j] * buf[2 * j] + buf[2 * j + 1] * buf[2 * j + 1]);
		}
		floor.add_row(row.data(), (int)row.size());
	}
}

double IqNoise::audio_ms_per_hz() const
{
	// a bin holds s times the sum of the window's squares
	const double b = floor.bin_power();
	return b > 0 ? b / wsum2 / (2.0 * RATE) : 0.0;
}

// ---- one decoder's channel ---------------------------------------------------

IqChannel::IqChannel()
{
	// The channel's 4 kHz, mixed to -2 kHz .. +2 kHz, is cut out by this
	// filter and brought to 8 kHz; then it is moved up by 2 kHz and its real
	// part is the audio. -6 dB at the channel's edges (0 and 4000 Hz audio),
	// flat from about 100 Hz to 3900 Hz, about 100 dB down 100 Hz outside them.
	taps = lowpass(511, 2000.0 / RATE);
	reset();
}

void IqChannel::reset()
{
	hist.assign(4 * taps.size(), 0.f);
	at = 0;
	odd = 0;
	ph_in = 0;
	ph_out = 0;
}

void IqChannel::set_band(double centre_hz, double width_hz)
{
	double lo = centre_hz - width_hz / 2, hi = centre_hz + width_hz / 2;
	if (lo < 0) lo = 0;
	if (hi > AUDIO_HZ) hi = AUDIO_HZ;
	if (hi - lo < 100) {   // at least 100 Hz, inside the channel
		const double c = std::min(std::max(centre_hz, 50.0), AUDIO_HZ - 50.0);
		lo = c - 50; hi = c + 50;
	}
	const double w = hi - lo, c = (lo + hi) / 2;
	if (w == width && c == centre) return;
	width = w;
	centre = c;
	if (w >= AUDIO_HZ) { ctaps.clear(); return; }
	// A low-pass of half the width, moved up to the passband's place in the
	// mixed-down channel (c - 2000 Hz); its phase is 0 at its middle tap, so
	// its delay is the whole channel's. hist is oldest first: tap k meets the
	// sample len - 1 - k back.
	const std::vector<float> lp = lowpass((int)taps.size(), w / 2 / RATE);
	const double f0 = (c - AUDIO_HZ / 2.0) / RATE, mid = (taps.size() - 1) / 2.0;
	ctaps.resize(2 * lp.size());
	for (size_t k = 0; k < lp.size(); k++) {
		const double ph = -2 * PI * f0 * ((double)k - mid);
		ctaps[2 * k] = (float)(lp[k] * cos(ph));
		ctaps[2 * k + 1] = (float)(lp[k] * sin(ph));
	}
}

void IqChannel::process(const float *in, size_t n, std::vector<float> &out)
{
	const size_t len = taps.size();
	// The middle of the channel's audio (dial + 2 kHz) goes to 0 Hz.
	const double step = (offset + AUDIO_HZ / 2.0) / RATE;
	for (size_t i = 0; i < n; i++) {
		const double c = cos(2 * PI * ph_in), s = sin(2 * PI * ph_in);
		ph_in -= step;
		ph_in -= floor(ph_in);
		const double xi = in[2 * i], xq = in[2 * i + 1];
		push(hist, len, at, (float)(xi * c - xq * s), (float)(xi * s + xq * c));
		if (++odd < 2) continue;
		odd = 0;
		double yi, yq;
		if (ctaps.empty()) fir(taps, hist, at, yi, yq);
		else {
			const float *h = &hist[2 * at], *t = ctaps.data();
			double si = 0, sq = 0;
			for (size_t k = 0; k < len; k++) {
				si += t[2 * k] * h[2 * k] - t[2 * k + 1] * h[2 * k + 1];
				sq += t[2 * k] * h[2 * k + 1] + t[2 * k + 1] * h[2 * k];
			}
			yi = si; yq = sq;
		}
		// Up by 2 kHz at 8 kHz is a quarter turn a sample: 1, j, -1, -j.
		// The real part of y times that.
		const int q = ph_out;
		ph_out = (q + 1) & 3;
		const double re = q == 0 ? yi : q == 1 ? -yq : q == 2 ? -yi : yq;
		out.push_back((float)re);
	}
}

// ---- FFT ---------------------------------------------------------------------

void fft(double *d, size_t n)
{
	for (size_t i = 1, j = 0; i < n; i++) {
		size_t bit = n >> 1;
		for (; j & bit; bit >>= 1) j ^= bit;
		j ^= bit;
		if (i < j) {
			double t = d[2 * i]; d[2 * i] = d[2 * j]; d[2 * j] = t;
			t = d[2 * i + 1]; d[2 * i + 1] = d[2 * j + 1]; d[2 * j + 1] = t;
		}
	}
	for (size_t len = 2; len <= n; len <<= 1) {
		const double ang = -2 * PI / (double)len;
		const double wr = cos(ang), wi = sin(ang);
		for (size_t i = 0; i < n; i += len) {
			double cr = 1, ci = 0;
			for (size_t k = 0; k < len / 2; k++) {
				double *a = d + 2 * (i + k), *b = d + 2 * (i + k + len / 2);
				double tr = b[0] * cr - b[1] * ci, ti = b[0] * ci + b[1] * cr;
				b[0] = a[0] - tr; b[1] = a[1] - ti;
				a[0] += tr; a[1] += ti;
				double nr = cr * wr - ci * wi;
				ci = cr * wi + ci * wr;
				cr = nr;
			}
		}
	}
}

}
