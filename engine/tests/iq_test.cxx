// iq_test.cxx -- the IQ decimator and the window's spectrum at the rates a
// TCI server may send (48 kHz to 1536 kHz): a tone lands at its offset with
// its level, a strong signal that would fold into the window after
// decimation is kept out, a window moved inside the stream (set_shift) shows
// what is there, and the TCI thread keeps up with real time. The noise
// across the window (IqNoise) reads what a decoder's channel holds, with
// strong stations in the window and after the noise rises.
#include "../iq.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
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

	// The noise across the window: complex white noise of mean square s at
	// 16 kHz, with three carriers 50 dB above the noise in a 16 Hz bin (two
	// of them inside the channel), after 1 s of noise 30 dB quieter.
	{
		const double PI = 3.14159265358979323846;
		std::mt19937 rng(7);
		std::normal_distribution<double> g(0.0, 1.0);
		const double s = 1e-6;   // -60 dBFS
		iq::IqNoise noise;
		std::vector<float> blk;
		double ms = 0;
		long ms_n = 0;
		bool late = false;
		const int quiet_n = iq::RATE, n = 4 * iq::RATE;
		for (int k0 = 0; k0 < quiet_n + n; k0 += 800) {
			blk.clear();
			for (int k = k0; k < k0 + 800; k++) {
				const double a = k < quiet_n ? sqrt(s / 2 / 1000) : sqrt(s / 2);
				double i = a * g(rng), q = a * g(rng);
				if (k >= quiet_n) {
					// stations: steady carriers (hard keying would splash
					// clicks over the whole window, which is noise too)
					for (double f : { -3100.0, 250.0, 1730.0 }) {
						i += 0.01 * cos(2 * PI * f * k / iq::RATE);
						q += 0.01 * sin(2 * PI * f * k / iq::RATE);
					}
				}
				blk.push_back((float)i);
				blk.push_back((float)q);
			}
			noise.feed(blk.data(), blk.size() / 2);
			// From 350 ms after the noise rose (the meter needs four rows of
			// 64 ms of it) the figure is within 1 dB.
			if (k0 >= quiet_n + iq::RATE * 35 / 100 && !late) {
				const double want = s / (2.0 * iq::RATE), got = noise.audio_ms_per_hz();
				if (!(got > 0) || fabs(10 * log10(got / want)) > 1.0) {
					char m[160];
					snprintf(m, sizeof m, "%.2f s: the window's noise reads %.1f dB off once it has risen", k0 / (double)iq::RATE, got > 0 ? 10 * log10(got / want) : -999.0);
					check(false, m);
					late = true;
				}
			}
		}
		if (!late) check(true, "the window's noise is followed within 350 ms when it rises by 30 dB");
		const double want = s / (2.0 * iq::RATE), got = noise.audio_ms_per_hz();
		char msg[160];
		snprintf(msg, sizeof msg, "the window's noise, under three stations, reads %+.2f dB from the noise (within 0.3)", 10 * log10(got / want));
		check(fabs(10 * log10(got / want)) < 0.3, msg);
		// What a channel holds of that noise: its audio's mean square over 4 kHz.
		iq::IqChannel c2;
		c2.set_offset(-2000);
		std::vector<float> wn, out;
		for (int k = 0; k < n; k++) { wn.push_back((float)(sqrt(s / 2) * g(rng))); wn.push_back((float)(sqrt(s / 2) * g(rng))); }
		c2.process(wn.data(), wn.size() / 2, out);
		for (size_t j = 1000; j < out.size(); j++) { ms += (double)out[j] * out[j]; ms_n++; }
		const double per_hz = ms / ms_n / iq::AUDIO_HZ;
		snprintf(msg, sizeof msg, "a channel's audio holds %+.2f dB of that per hertz (within 0.3: its edges are -6 dB)", 10 * log10(per_hz / got));
		check(fabs(10 * log10(per_hz / got)) < 0.3, msg);
	}

	{
		// A passband to suit the mode (IQ#6): a tone inside it comes through
		// as in the whole channel; one 1 kHz away is gone; moving the centre
		// does not make the audio's phase jump.
		const double PI = 3.14159265358979323846;
		auto tone = [&](double audio_hz, double centre, double width, double move_to, std::vector<float> &out) {
			iq::IqChannel ch;
			ch.set_offset(-2000);          // audio a is at -2000 + a in the window
			ch.set_band(centre, width);
			std::vector<float> in;
			const int n = iq::RATE * 2;
			for (int k = 0; k < n; k++) {
				const double ph = 2 * PI * (-2000 + audio_hz) * k / iq::RATE;
				in.push_back((float)(0.1 * cos(ph)));
				in.push_back((float)(0.1 * sin(ph)));
			}
			ch.process(in.data(), (size_t)n / 2, out);
			if (move_to > 0) ch.set_band(move_to, width);
			ch.process(in.data() + n, (size_t)n / 2, out);
		};
		auto rms = [](const std::vector<float> &v, size_t from, size_t to) {
			double s = 0;
			for (size_t i = from; i < to; i++) s += (double)v[i] * v[i];
			return sqrt(s / (double)(to - from));
		};
		std::vector<float> whole, narrow, far, moved;
		tone(1500, 2000, 4000, 0, whole);
		tone(1500, 1500, 500, 0, narrow);
		tone(2500, 1500, 500, 0, far);
		const double w = rms(whole, 2000, whole.size()), nr = rms(narrow, 2000, narrow.size()), fr = rms(far, 2000, far.size());
		char msg[160];
		snprintf(msg, sizeof msg, "a 500 Hz passband at 1500 Hz: a tone at 1500 comes through %+.2f dB from the whole channel (within 0.1)", 20 * log10(nr / w));
		check(fabs(20 * log10(nr / w)) < 0.1, msg);
		snprintf(msg, sizeof msg, "... and a tone at 2500 Hz, 750 Hz past its edge, is %.0f dB down (at least 70)", 20 * log10(w / fr));
		check(20 * log10(w / fr) > 70, msg);
		// The tone at 1500, with the passband moved from 1500 to 1560 half
		// way: its audio stays one steady sine (no jump in phase or level).
		tone(1500, 1500, 500, 1560, moved);
		double worst = 0;
		// fit the phase on the first half, then measure the error over all of it
		double c = 0, s = 0;
		for (size_t i = 2000; i < 8000; i++) { c += moved[i] * cos(2 * PI * 1500 * (double)i / iq::AUDIO_RATE); s += moved[i] * sin(2 * PI * 1500 * (double)i / iq::AUDIO_RATE); }
		const double amp = 2 * sqrt(c * c + s * s) / 6000, ph = atan2(-s, c);
		for (size_t i = 2000; i < moved.size(); i++) {
			const double e = fabs(moved[i] - amp * cos(2 * PI * 1500 * (double)i / iq::AUDIO_RATE + ph));
			if (e > worst) worst = e;
		}
		snprintf(msg, sizeof msg, "moving the passband's centre leaves a steady tone as it was: worst error %.1f dB below it (at least 40)", 20 * log10(amp / worst));
		check(20 * log10(amp / worst) > 40, msg);
	}

	{
		// The stopbands (IQ#17): at least 95 dB kept out, measured on the
		// samples themselves (the spectrum's own window would cap it).
		const double PI = 3.14159265358979323846;
		// The share of a full-scale tone at f in a stream at rate that comes
		// out of the decimator, at the frequency it folds to.
		auto fold_db = [&](int rate, double f) {
			iq::IqDecimator dec;
			dec.set_rate(rate);
			const size_t n = (size_t)rate / 2;
			std::vector<float> in(2 * n), out;
			for (size_t k = 0; k < n; k++) {
				const double a = 2 * PI * f * (double)k / rate;
				in[2 * k] = (float)cos(a);
				in[2 * k + 1] = (float)sin(a);
			}
			dec.process(in.data(), n, out);
			double ms = 0;
			size_t m = 0;
			for (size_t k = 200; k < out.size() / 2; k++, m++) ms += (double)out[2 * k] * out[2 * k] + (double)out[2 * k + 1] * out[2 * k + 1];
			return 10 * log10(ms / (double)m + 1e-30);
		};
		for (int rate : { 48000, 96000, 192000 }) {
			double worst = -999;
			// everything from 11.5 kHz up to the stream's edge folds into the window or next to it
			for (double f = 11500; f < rate / 2.0; f += rate == 48000 ? 250 : 1000) {
				worst = std::max(worst, fold_db(rate, f));
				worst = std::max(worst, fold_db(rate, -f));
			}
			snprintf(msg, sizeof msg, "%d Hz: a full-scale tone from 11.5 kHz out is at most %.1f dB after the decimator (at least 95 down)", rate, worst);
			check(worst < -95, msg);
		}
		snprintf(msg, sizeof msg, "48000 Hz: a tone at 4.5 kHz, the window's edge, comes through at %+.4f dB (flat within 0.01)", fold_db(48000, 4500));
		check(fabs(fold_db(48000, 4500)) < 0.01, msg);
		// A channel (dial 2000 Hz below the window's centre: its middle at 0)
		// against a tone in the window outside it.
		auto chan_db = [&](double f) {
			iq::IqChannel ch;
			ch.set_offset(-2000);
			const int n = iq::RATE;
			std::vector<float> in(2 * (size_t)n), out;
			for (int k = 0; k < n; k++) {
				const double a = 2 * PI * f * k / iq::RATE;
				in[2 * (size_t)k] = (float)cos(a);
				in[2 * (size_t)k + 1] = (float)sin(a);
			}
			ch.process(in.data(), (size_t)n, out);
			double ms = 0;
			for (size_t k = 600; k < out.size(); k++) ms += (double)out[k] * out[k];
			return 10 * log10(2 * ms / (double)(out.size() - 600) + 1e-30);   // a real sine's mean square is half
		};
		const double inside = chan_db(-500);
		double worst = -999, at = 0;
		for (double f = 2100; f <= 4500; f += 50)
			for (double s : { -1.0, 1.0 }) {
				const double v = chan_db(s * f) - inside;
				if (v > worst) { worst = v; at = s * f; }
			}
		snprintf(msg, sizeof msg, "a channel keeps out a tone 100 Hz or more past its edges: at most %.1f dB (at %+.0f Hz; at least 95 down)", worst, at);
		check(worst < -95, msg);
	}

	{
		// The noise blanker (IQ#7).
		const double PI = 3.14159265358979323846;
		std::mt19937 rng(11);
		std::normal_distribution<double> g(0.0, 1.0);
		const double sigma = 1e-3;   // each of I and Q: -57 dBFS of noise
		// 2 s of noise at rate, with clicks (one sample, 60 dB over the
		// noise's power) every 20 ms, and a carrier (power over the noise's,
		// dB) keyed on and off every 20 ms with hard edges.
		auto make = [&](int rate, bool clicks, double carrier_db) {
			std::vector<float> v(2 * (size_t)rate * 2);
			const double amp = sqrt(2 * sigma * sigma * pow(10.0, carrier_db / 10));
			for (size_t k = 0; k < v.size() / 2; k++) {
				double i = sigma * g(rng), q = sigma * g(rng);
				if (carrier_db > -100 && (k * 1000 / (size_t)rate / 20) % 2 == 1) {
					const double a = 2 * PI * 3000 * (double)k / rate;
					i += amp * cos(a);
					q += amp * sin(a);
				}
				if (clicks && k % ((size_t)rate / 50) == (size_t)rate / 100) { i += sigma * 1000; q -= sigma * 700; }
				v[2 * k] = (float)i;
				v[2 * k + 1] = (float)q;
			}
			return v;
		};
		auto run = [&](int rate, const std::vector<float> &in, std::vector<float> &out) {
			iq::IqBlanker nb;
			nb.set_rate(rate);
			nb.set_level(15);
			out = in;
			for (size_t k = 0; k < out.size() / 2; k += 2400) nb.process(&out[2 * k], std::min<size_t>(2400, out.size() / 2 - k));
			return nb;
		};
		std::vector<float> in = make(48000, false, -200), out;
		iq::IqBlanker nb = run(48000, in, out);
		const size_t d = nb.delay();
		bool same = true;
		for (size_t k = d; k < in.size() / 2 && same; k++) same = out[2 * k] == in[2 * (k - d)] && out[2 * k + 1] == in[2 * (k - d) + 1];
		snprintf(msg, sizeof msg, "blanker on plain noise: %llu of %llu samples blanked (none), the stream comes out %zu samples late and otherwise as it went in", nb.blanked(), nb.seen(), d);
		check(nb.blanked() == 0 && same, msg);
		for (int rate : { 48000, 192000 }) {
			in = make(rate, true, -200);
			nb = run(rate, in, out);
			double peak = 0;
			for (size_t k = (size_t)rate / 10; k < out.size() / 2; k++) peak = std::max(peak, hypot((double)out[2 * k], (double)out[2 * k + 1]));
			const double per = (double)nb.blanked() / 99.0;
			snprintf(msg, sizeof msg, "%d Hz: 100 clicks 60 dB over the noise: the loudest sample left is %.1f sigma, %.1f samples blanked a click (%.0f us)", rate, peak / sigma, per, 1e6 * per / rate);
			check(peak < 6 * sigma && per >= 1 && per * 1e6 / rate < 200, msg);
			in = make(rate, false, 60);
			nb = run(rate, in, out);
			snprintf(msg, sizeof msg, "%d Hz: a carrier 60 dB over the noise keyed on and off every 20 ms with hard edges: %llu samples blanked (none)", rate, nb.blanked());
			check(nb.blanked() == 0, msg);
			in = make(rate, true, 20);
			nb = run(rate, in, out);
			snprintf(msg, sizeof msg, "%d Hz: the clicks over that carrier at +20 dB: %llu samples blanked (some: they stand 40 dB over it)", rate, nb.blanked());
			check(nb.blanked() > 0, msg);
		}
	}

	iq::IqDecimator d;
	check(!d.set_rate(3072000) && !d.set_rate(40000) && !d.set_rate(50000), "rates outside 48 to 1536 kHz, or not a multiple of 16 kHz, are refused");
	return failures ? 1 : 0;
}
