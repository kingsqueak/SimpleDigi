// level_lift_test.cxx -- the receive level lift (host/level_lift.h): quiet
// noise is raised to the level the modems were made for, noise at a sound
// card's usual level is left exactly as it is, a narrow-filtered radio's
// audio is not raised past the cap, a strong station starting after a quiet
// spell does not get the quiet spell's gain (nor one starting in a block's
// last few samples after digital silence), and held input (the quiet noise
// a host feeds after a recording) does not move the gain.
#include "level_lift.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>

static int failures = 0;
static void check(bool ok, const char *what, double got)
{
	printf("%s: %s (%.2f)\n", ok ? "ok" : "FAIL", what, got);
	if (!ok) failures++;
}

// Gaussian white noise of RMS rms, from a fixed seed
struct Noise {
	uint32_t s = 1;
	double uni() { s = s * 1664525u + 1013904223u; return ((s >> 8) + 0.5) / 16777216.0; }
	double operator()(double rms) { return rms * std::sqrt(-2.0 * std::log(uni())) * std::cos(2.0 * M_PI * uni()); }
};

static double db(double ms) { return 10.0 * std::log10(ms); }

// Feed seconds of gen() in 512-sample blocks; the mean square of what came
// out over the last second.
template <class F>
static double run(simpledigi::LevelLift &l, double seconds, F gen, bool same = false, bool *unchanged = nullptr)
{
	const int B = 512;
	long blocks = (long)(seconds * 8000 / B), last = 8000 / B;
	double sq = 0; long n = 0;
	std::vector<double> buf(B), orig(B);
	for (long k = 0; k < blocks; k++) {
		for (int i = 0; i < B; i++) orig[i] = buf[i] = gen();
		l.apply(buf.data(), B);
		if (same && unchanged) for (int i = 0; i < B; i++) if (buf[i] != orig[i]) *unchanged = false;
		if (k >= blocks - last) { for (double v : buf) sq += v * v; n += B; }
	}
	return sq / n;
}

int main()
{
	using simpledigi::LevelLift;
	Noise nz;

	{	// an IQ channel's level: raised to the target
		LevelLift l;
		double out = db(run(l, 3, [&] { return nz(1e-5); }));
		check(std::fabs(out - LevelLift::NOISE_DB) < 1.0, "noise at -100 dBFS comes out at the target", out);
	}
	{	// a sound card's usual level: not touched, sample for sample
		LevelLift l;
		bool unchanged = true;
		run(l, 5, [&] { return nz(0.1); }, true, &unchanged);
		check(unchanged && l.gain_db() == 0.0, "noise at -20 dBFS passes unchanged", l.gain_db());
	}
	{	// a narrow filter: a 500 Hz band of noise, the rest empty. The median
		// reads the empty part, so the cap on the whole level holds it.
		LevelLift l;
		double y1 = 0, y2 = 0, x1 = 0, x2 = 0;
		const double a = 2 * std::cos(2 * M_PI * 1000.0 / 8000.0), r = 0.995;   // two-pole resonator at 1 kHz
		double out = db(run(l, 3, [&] {
			double x = nz(1e-6) + 1e-9 * nz(1.0);
			double y = x - x2 + r * a * y1 - r * r * y2;
			x2 = x1; x1 = x; y2 = y1; y1 = y;
			return y;
		}));
		// the cap holds the loudest 8 ms of 2 s, several dB over the mean
		check(out <= LevelLift::TOTAL_DB + 0.5 && out > LevelLift::TOTAL_DB - 9, "a narrow band of noise stops under the cap", out);
	}
	{	// a strong station after a quiet spell: its first block is capped
		LevelLift l;
		run(l, 3, [&] { return nz(1e-6); });
		std::vector<double> buf(512);
		for (int i = 0; i < 512; i++) buf[i] = 0.3 * std::sin(2 * M_PI * 1500.0 * i / 8000.0);
		l.apply(buf.data(), 512);
		double sq = 0; for (double v : buf) sq += v * v;
		check(db(sq / 512) <= LevelLift::TOTAL_DB + 0.1, "the first strong block is not given the quiet gain", db(sq / 512));
	}
	{	// a station starting in a block's last 64 samples after digital
		// silence: those samples are not raised past the cap
		LevelLift l;
		std::vector<double> buf(512, 0.0);
		for (int i = 448; i < 512; i++) buf[i] = 0.3 * std::sin(2 * M_PI * 1500.0 * i / 8000.0);
		l.apply(buf.data(), 512);
		double sq = 0; for (int i = 448; i < 512; i++) sq += buf[i] * buf[i];
		check(db(sq / 64) <= LevelLift::TOTAL_DB + 0.1, "a late start in the first block is not over-raised", db(sq / 64));
	}
	{	// held: the gain stays where the source left it
		LevelLift l;
		run(l, 3, [&] { return nz(1e-3); });   // -60 dBFS: about 37 dB up
		double before = l.gain_db();
		l.hold(true);
		run(l, 5, [&] { return nz(1e-7); });
		l.hold(false);
		check(std::fabs(l.gain_db() - before) < 0.01, "held input leaves the gain alone", l.gain_db() - before);
	}
	{	// digital silence: nothing to measure, the gain stays at 1
		LevelLift l;
		run(l, 2, [] { return 0.0; });
		check(l.gain_db() == 0.0, "digital silence is not raised", l.gain_db());
	}
	printf("%s\n", failures ? "FAILED" : "all passed");
	return failures ? 1 : 0;
}
