// level_lift.cxx -- see level_lift.h.
#include "level_lift.h"
#include <algorithm>
#include <cmath>
#include "gfft.h"

namespace simpledigi {

namespace {
// The mean square of the loudest stretch of SUB samples: a station that
// starts in a block's last few samples is not diluted by the quiet before it.
const int SUB = 64;
double loud_ms(const double *b, int n)
{
	double best = 0;
	for (int at = 0; at < n; at += SUB) {
		int k = std::min(SUB, n - at);
		double sq = 0;
		for (int i = 0; i < k; i++) sq += b[at + i] * b[at + i];
		best = std::max(best, sq / k);
	}
	return best;
}
const int LO_BIN = (int)std::ceil(300.0 * LevelLift::FFT_LEN / LevelLift::RATE);
const int HI_BIN = (int)std::floor(3700.0 * LevelLift::FFT_LEN / LevelLift::RATE);
double db_to_amp(double db) { return std::pow(10.0, db / 20.0); }
}

LevelLift::LevelLift()
	: fft(new g_fft<double>(FFT_LEN)), win(FFT_LEN), est(MEDIAN_BLOCKS), loud(HOLD_BLOCKS), x(FFT_LEN)
{
	for (int i = 0; i < FFT_LEN; i++) {
		win[i] = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / FFT_LEN);   // Hann
		wsum2 += win[i] * win[i];
	}
	acc.reserve(FFT_LEN);
	reset();
}

LevelLift::~LevelLift() { delete fft; }

void LevelLift::reset()
{
	acc.clear();
	est_at = est_n = 0;
	std::fill(loud.begin(), loud.end(), 0.0);
	loud_at = 0;
	gain = target = 1.0;
	measured = false;
}

double LevelLift::gain_db() const { return 20.0 * std::log10(gain); }

double LevelLift::loudest() const { return *std::max_element(loud.begin(), loud.end()); }

void LevelLift::measure()
{
	const double total_ms = loud_ms(acc.data(), FFT_LEN);
	double noise_ms = ext_noise;
	if (ext_noise < 0) {
		for (int i = 0; i < FFT_LEN; i++) x[i] = std::complex<double>(acc[i] * win[i], 0.0);
		fft->ComplexFFT(x.data());
		std::vector<double> p(HI_BIN - LO_BIN + 1);
		for (int k = LO_BIN; k <= HI_BIN; k++) p[k - LO_BIN] = std::norm(x[k]);
		// The 20th percentile: a signal may fill up to four fifths of the band
		// (PSK1000RC2 fills 70 %; with the median its own power read as noise
		// and the gain flipped by 4 dB in mid-transmission).
		const size_t q = p.size() / 5;
		std::nth_element(p.begin(), p.begin() + q, p.end());
		// White noise of mean square s gives each bin an exponential power of
		// mean s * sum(w^2); its 20th percentile is -ln(0.8) times the mean.
		noise_ms = p[q] / (-std::log(0.8) * wsum2);
	}
	if (!(noise_ms > 1e-30) || !(total_ms > 1e-30)) return;   // digital silence (or NaN), or not known yet: nothing to go by

	double noise = noise_ms;   // a noise from elsewhere is its own estimate already
	if (ext_noise < 0) {
		est[est_at] = noise_ms;
		est_at = (est_at + 1) % MEDIAN_BLOCKS;
		if (est_n < MEDIAN_BLOCKS) est_n++;
		std::vector<double> e(est.begin(), est.begin() + est_n);
		std::nth_element(e.begin(), e.begin() + e.size() / 2, e.end());
		noise = e[e.size() / 2];
	}

	loud[loud_at] = total_ms;
	loud_at = (loud_at + 1) % HOLD_BLOCKS;
	const double n_amp = db_to_amp(NOISE_DB), t_amp = db_to_amp(TOTAL_DB);
	double g = std::min(n_amp / std::sqrt(noise), t_amp / std::sqrt(loudest()));
	target = std::max(1.0, std::min(g, db_to_amp(MAX_DB)));
	if (!measured) gain = target;
	measured = true;
}

void LevelLift::apply(double *buf, int n)
{
	static const double rise = db_to_amp(RISE_DB_S / RATE);
	// Measure first, then scale: a block's own transform counts for that
	// block, so the very first one already gets its gain (a decoder that saw
	// the source's level first and then a jump of 60 dB, NAVTEX for one,
	// lost a third of its text to it).
	if (!held) {
		for (int i = 0; i < n; i++) {
			acc.push_back(buf[i]);
			if ((int)acc.size() == FFT_LEN) {
				measure();
				acc.clear();
			}
		}
	}
	// The cap on the whole level goes by this block too, for a block shorter
	// than a transform: when a strong station starts after a quiet spell the
	// gain the quiet set must not reach it.
	if (measured && !held && n > 0) {
		const double sq = loud_ms(buf, n);
		if (sq > loudest() && sq > 1e-30) {
			const double cap = std::max(1.0, db_to_amp(TOTAL_DB) / std::sqrt(sq));
			if (cap < target) target = cap;
			if (cap < gain) gain = cap;
		}
	}
	for (int i = 0; i < n; i++) {
		if (gain > target) gain = target;            // falls at once
		else if (gain < target) gain = std::min(target, gain * rise);
		buf[i] *= gain;
	}
}

} // namespace simpledigi
