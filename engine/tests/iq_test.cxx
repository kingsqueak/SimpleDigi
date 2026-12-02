// iq_test.cxx -- the IQ decimator and the window's spectrum at the rates a
// TCI server may send (48 kHz to 1536 kHz): a tone lands at its offset with
// its level, a strong signal that would fold into the window after
// decimation is kept out, a window moved inside the stream (set_shift) shows
// what is there, and the TCI thread keeps up with real time.
#include "../iq.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

static int failures = 0;
static void check(bool ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok) failures++;
}

static double level_db(unsigned char b) { return b == 0 ? -200 : iq::IqSpectrum::REF_DB - (255 - b) * 0.5; }

// The window's spectrum after 2 s of IQ at rate, decimated with the window's
// centre shift Hz from the stream's: tones (offset Hz, magnitude) in the stream.
static std::vector<unsigned char> window_row(int rate, double shift, std::initializer_list<std::pair<double, double>> tones, double *secs)
{
	const double PI = 3.14159265358979323846;
	iq::IqDecimator dec;
	std::vector<unsigned char> row;
	if (!dec.set_rate(rate)) return row;
	dec.set_shift(shift);
	const size_t n = (size_t)rate * 2;
	std::vector<float> in(2 * n);
	for (size_t k = 0; k < n; k++) {
		double i = 0, q = 0;
		for (auto &t : tones) {
			double a = 2 * PI * t.first * (double)k / rate;
			i += t.second * cos(a);
			q += t.second * sin(a);
		}
		in[2 * k] = (float)i;
		in[2 * k + 1] = (float)q;
	}
	std::vector<float> out;
	out.reserve(2 * (n / (rate / iq::RATE) + 1));
	auto t0 = std::chrono::steady_clock::now();
	for (size_t k = 0; k < n; k += 4096) dec.process(&in[2 * k], std::min<size_t>(4096, n - k), out);
	if (secs) *secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	if (out.size() / 2 != (size_t)iq::RATE * 2) return row;
	iq::IqSpectrum spec;
	size_t at = 0, m = out.size() / 2;
	while (at < m) {
		bool ready;
		at += spec.feed(&out[2 * at], m - at, ready);
		if (ready) spec.row(row);
	}
	return row;
}

int main()
{
	char msg[300];
	for (int rate : { 48000, 768000, 1536000 }) {
		// A tone at +2000 Hz, magnitude 0.001 (-60 dBFS), and a full-scale one
		// at +30000 Hz, which after decimation to 16 kHz would fold onto
		// -2000 Hz if the filter let it through.
		double secs = 0;
		std::vector<unsigned char> row = window_row(rate, 0, { { 2000, 0.001 }, { 30000, 1.0 } }, &secs);
		snprintf(msg, sizeof msg, "%d Hz: 2 s of IQ decimated in %.3f s", rate, secs);
		check(secs < 0.5, msg);
		if (row.size() != (size_t)iq::SPAN_HZ) { check(false, "16 kHz out, a row of the window"); continue; }
		const int plus = iq::HALF_SPAN_HZ + 2000, minus = iq::HALF_SPAN_HZ - 2000;
		snprintf(msg, sizeof msg, "%d Hz: the tone at +2000 Hz reads %.1f dBFS (-60)", rate, level_db(row[plus]));
		check(fabs(level_db(row[plus]) + 60) < 0.6, msg);
		snprintf(msg, sizeof msg, "%d Hz: a 0 dBFS signal at +30 kHz shows %.1f dBFS at its fold, -2000 Hz", rate, level_db(row[minus]));
		check(level_db(row[minus]) < -90, msg);   // 90 dB kept out (95 at 48 kHz, 117 above)

		// The window moved to the far edge of what the stream gives clean:
		// a tone 1000 Hz above the new centre reads +1000 at its level, and
		// the tone at the stream's own centre stays out.
		const double far = floor(iq::IqDecimator::max_shift(rate));
		row = window_row(rate, far, { { far + 1000, 0.001 }, { 0, 0.1 } }, &secs);
		if (row.size() != (size_t)iq::SPAN_HZ) { check(false, "a row of the moved window"); continue; }
		snprintf(msg, sizeof msg, "%d Hz: window moved %+.0f Hz: a tone 1000 Hz above its centre reads %.1f dBFS (-60)", rate, far, level_db(row[iq::HALF_SPAN_HZ + 1000]));
		check(fabs(level_db(row[iq::HALF_SPAN_HZ + 1000]) + 60) < 0.6, msg);
		int worst = 0;
		for (size_t b = 0; b < row.size(); b++) if (b + 20 < (size_t)iq::HALF_SPAN_HZ + 1000 || b > (size_t)iq::HALF_SPAN_HZ + 1020) worst = std::max<int>(worst, row[b]);
		snprintf(msg, sizeof msg, "%d Hz: the rest of the moved window stays below %.1f dBFS", rate, level_db((unsigned char)worst));
		check(level_db((unsigned char)worst) < -100, msg);
	}
	// A level above the top of the scale reads at the top, never wraps.
	std::vector<unsigned char> row = window_row(48000, 0, { { 1000, 0.5 } }, nullptr);
	check(row.size() == (size_t)iq::SPAN_HZ && row[iq::HALF_SPAN_HZ + 1000] == 255, "a -6 dBFS tone, above the scale's top (-40 dBFS), reads 255");
	iq::IqDecimator d;
	check(!d.set_rate(3072000) && !d.set_rate(40000) && !d.set_rate(50000), "rates outside 48 to 1536 kHz, or not a multiple of 16 kHz, are refused");
	return failures ? 1 : 0;
}
