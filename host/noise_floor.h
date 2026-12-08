// noise_floor.h -- the noise alone, measured underneath the signals.
//
// A squelch has to know how strong the noise is to tell a weak signal from
// none (code review 2026-12-07, IQ#5). fldigi's modems each guessed it in
// their own way, mostly from a few bins beside their own carrier, and their
// squelches let noise through as text: up to 17,900 characters a minute in
// 8PSK at the default squelch (tests/sweep/awgn.md).
//
// This measures it once for everything that hears the same audio (or IQ
// window), from rows of power per frequency bin, each the |X|^2 of one
// transform with the same window and length, the rows independent (no
// overlap): the last ROWS rows (about 2 s) are pooled. The window should be
// window() below (Blackman-Harris), whose low sidelobes keep a strong
// station's skirt to a few bins; with three carriers 50 dB up in the window
// the figure reads 0.2 dB high (engine/tests/iq_test.cxx). In white noise each
// bin's power has an exponential distribution, so:
//
//   - bins that a radio's filter has emptied (their two-second average under
//     a quarter of the median bin's) are left out: they would read as very
//     quiet noise;
//   - of the rest, the quietest three tenths are averaged. For exponential
//     values that mean is 0.167758 of the whole mean (1 - q e^-q / (1 - e^-q),
//     q = -ln 0.7), so a signal may fill up to seven tenths of the band
//     (PSK1000RC2 fills 70 %, host/level_lift.h) and still not count as
//     noise.
//   - when the noise rises (the receiver starts, a band opens, a quiet
//     recording ends) the quiet rows would hold the figure down for more
//     than a second, and every squelch would take the noise for a signal:
//     8PSK1000F printed 100 characters a minute from that alone. So when the
//     newest row's quiet part (the mean of its quietest three tenths) is
//     more than RISE times the median of the older rows' quiet parts, the
//     older rows are dropped and the figure comes from the rows since. On
//     steady noise a row's quiet part wanders by about a tenth. A row whose
//     quiet part is under DEPTH of its loudest bin is digital silence, or a
//     clean recording's signal and its skirts, and never counts as a rise
//     (a row's median did, and in a clean recording the skirts kept
//     restarting the figure); nor does a row after rows of silence, where
//     the figure is 0 and any power is heard as a signal anyway. The
//     figure is known() from the first row on, at the start as after a
//     rise: a squelch kept shut until MIN_ROWS rows had come lost the first
//     characters of fast modes whenever a strong station's key-up splashed
//     across the band, and of recordings that start with their signal.
//     When the noise falls the quietest three tenths follow within about
//     half a second.
//
// Header only: the engine's IQ window (engine/iq.cxx) and the audio
// spectrum (host/audio_spectrum.cxx) both use it.
#ifndef SIMPLEDIGI_NOISE_FLOOR_H
#define SIMPLEDIGI_NOISE_FLOOR_H
#include <algorithm>
#include <cmath>
#include <vector>

namespace simpledigi {

class NoiseFloor {
public:
	// Blackman-Harris (4 terms), n points: sidelobes 92 dB down, so a strong
	// carrier's skirt lifts no more than four bins on each side.
	static std::vector<double> window(int n)
	{
		std::vector<double> w((size_t)n);
		const double pi = 3.14159265358979323846;
		for (int i = 0; i < n; i++) {
			const double x = 2.0 * pi * i / n;
			w[(size_t)i] = 0.35875 - 0.48829 * cos(x) + 0.14128 * cos(2 * x) - 0.01168 * cos(3 * x);
		}
		return w;
	}

	enum { ROWS = 32, MIN_ROWS = 4 };
	static constexpr double QUIET = 0.3;          // the share of the values averaged
	static constexpr double QUIET_MEAN = 0.167758;   // their mean, as a share of the whole mean
	static constexpr double EMPTY = 0.25;         // a bin under this times the median bin is outside the radio's filter
	static constexpr double RISE = 2.0;           // the newest row this much louder: the noise rose
	static constexpr double DEPTH = 1e-6;         // a quiet part under this times the loudest bin: silence

	// n bins: one row, the band to measure from.
	void add_row(const double *p, int n)
	{
		if (n <= 0) return;
		if ((int)rows.size() != ROWS || bins != n) { rows.assign(ROWS, std::vector<double>(n, 0.0)); med.assign(ROWS, 0.0); silent.assign(ROWS, 0); bins = n; at = count = 0; }
		std::copy(p, p + n, rows[at].begin());
		sorted.assign(p, p + n);
		const size_t q = (size_t)(QUIET * n) > 0 ? (size_t)(QUIET * n) : 1;
		std::nth_element(sorted.begin(), sorted.begin() + q, sorted.end());
		double s = 0;
		for (size_t i = 0; i < q; i++) s += sorted[i];
		med[at] = s / q;
		const double loudest = *std::max_element(p, p + n);
		quiet_row = !(med[at] > DEPTH * loudest);
		silent[at] = quiet_row;
		at = (at + 1) % ROWS;
		if (count < ROWS) count++;
		estimate();
	}
	void reset() { rows.clear(); bins = at = count = 0; mean = 0; }
	// The mean power a bin holds on noise alone, in the rows' units; 0
	// before the first row (not known()), or in digital silence.
	double bin_power() const { return mean; }
	bool known() const { return count > 0; }

private:
	void estimate()
	{
		if (count >= 2 && !quiet_row) {
			sorted.clear();
			int n_silent = 0;
			for (int i = 2; i <= count; i++) {
				sorted.push_back(med[(at - i + ROWS) % ROWS]);
				n_silent += silent[(at - i + ROWS) % ROWS];
			}
			std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
			if (2 * n_silent < count - 1 && med[(at - 1 + ROWS) % ROWS] > RISE * sorted[sorted.size() / 2])
				count = 1;   // the noise rose: forget the rest
		}
		mean = count > 0 ? over(count) : 0;
	}
	// The figure from the newest n rows.
	double over(int n)
	{
		avg.assign(bins, 0.0);
		for (int i = 1; i <= n; i++) {
			const std::vector<double> &r = rows[(at - i + ROWS) % ROWS];
			for (int k = 0; k < bins; k++) avg[k] += r[k];
		}
		sorted = avg;
		std::nth_element(sorted.begin(), sorted.begin() + bins / 2, sorted.end());
		// on fewer than MIN_ROWS rows a bin's average is too rough for
		// this: one row's noise bins fall under a quarter of the median
		// one time in six
		const double floor = n >= MIN_ROWS ? EMPTY * sorted[bins / 2] : 0.0;
		pool.clear();
		for (int k = 0; k < bins; k++) {
			if (!(avg[k] >= floor)) continue;   // outside the filter (or NaN)
			for (int i = 1; i <= n; i++) pool.push_back(rows[(at - i + ROWS) % ROWS][k]);
		}
		if (pool.size() < 8) return 0;
		const size_t q = (size_t)(QUIET * pool.size());
		std::nth_element(pool.begin(), pool.begin() + q, pool.end());
		double s = 0;
		for (size_t i = 0; i < q; i++) s += pool[i];
		const double m = q ? s / q / QUIET_MEAN : 0;
		return m > 1e-300 ? m : 0;
	}
	std::vector<std::vector<double>> rows;
	std::vector<double> avg, sorted, pool, med;   // med: each row's quiet part
	std::vector<char> silent;                     // each row: digital silence
	int bins = 0, at = 0, count = 0;
	bool quiet_row = false;   // the newest row is digital silence
	double mean = 0;
};

} // namespace simpledigi
#endif
