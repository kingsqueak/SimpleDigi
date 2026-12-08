// audio_spectrum.cxx -- see audio_spectrum.h
#include "audio_spectrum.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "gfft.h"

namespace simpledigi {

namespace {
const double PI = 3.14159265358979323846;   // M_PI, which not every compiler defines
// The band the noise is measured from when it is measured here: the
// usual radio passband, short of the channel's edges.
const int NOISE_LO = (int)std::ceil(300.0 * AudioSpectrum::SHORT_LEN / AudioSpectrum::RATE);
const int NOISE_HI = (int)std::floor(3700.0 * AudioSpectrum::SHORT_LEN / AudioSpectrum::RATE);
// How far the measured noise may be off (one standard deviation, as a share
// of it): added to band_snr()'s sigma, which otherwise shrinks without end
// in a wide band over a long time.
const double NOISE_ERR = 0.03;
}

AudioSpectrum::AudioSpectrum()
	: circ(FFT_LEN, 0.0), win(FFT_LEN), pwr(SPAN + 1, 0.0), buf(FFT_LEN),
	  fft(new g_fft<double>(FFT_LEN)),
	  swin(SHORT_LEN), nwin(NoiseFloor::window(SHORT_LEN)), rows(ROWS, std::vector<double>(SHORT_LEN / 2 + 1, 0.0)),
	  nrow(NOISE_HI - NOISE_LO + 1), row_noise(ROWS, 0.0), sbuf(SHORT_LEN), sfft(new g_fft<double>(SHORT_LEN))
{
	for (double w : nwin) nwsum2 += w * w;
	for (int i = 0; i < FFT_LEN; i++) {          // Blackman
		double x = 2.0 * PI * i / (FFT_LEN - 1);
		win[i] = 0.42 - 0.5 * cos(x) + 0.08 * cos(2 * x);
		lwsum2 += win[i] * win[i];
	}
	for (int i = 0; i < SHORT_LEN; i++) {        // Hann
		swin[i] = 0.5 - 0.5 * cos(2.0 * PI * i / SHORT_LEN);
		swsum2 += swin[i] * swin[i];
	}
	// On white noise two bins m apart are correlated by
	// sum(w^2 e^(-j 2 pi m n / N)) / sum(w^2); their powers by its square.
	// For Hann: 1, 4/9, 1/36, then 0.
	for (int m = 0; m < 8; m++) {
		double re = 0, im = 0;
		for (int i = 0; i < SHORT_LEN; i++) {
			re += swin[i] * swin[i] * cos(2.0 * PI * m * i / SHORT_LEN);
			im -= swin[i] * swin[i] * sin(2.0 * PI * m * i / SHORT_LEN);
		}
		rho2.push_back((re * re + im * im) / (swsum2 * swsum2));
	}
}

AudioSpectrum::~AudioSpectrum() { delete fft; delete sfft; }

void AudioSpectrum::clear()
{
	std::fill(circ.begin(), circ.end(), 0.0);
	std::fill(pwr.begin(), pwr.end(), 0.0);
	fill = 0;
	row_at = rows_n = 0;
	own.reset();
	std::fill(row_noise.begin(), row_noise.end(), 0.0);
}

void AudioSpectrum::feed(const double *sig, int len)
{
	for (int n = 0; n < len; n++) {
		circ[FFT_LEN - BLOCK + fill] = sig[n];
		if (++fill < BLOCK) continue;
		transform();
		short_transform();
		memmove(circ.data(), circ.data() + BLOCK, (FFT_LEN - BLOCK) * sizeof(double));
		fill = 0;
	}
}

void AudioSpectrum::transform()
{
	const double vscale = 2.0 / FFT_LEN, scale = FFT_LEN / (double)RATE;
	std::fill(buf.begin(), buf.end(), std::complex<double>(0.0, 0.0));
	double *p = reinterpret_cast<double *>(buf.data());
	for (int i = 0; i < FFT_LEN; i++) p[i] = win[i] * circ[i] * vscale;
	fft->RealFFT(buf.data());
	for (int i = 1; i < SPAN; i++)
		pwr[i] = std::norm(buf[(int)round(scale * i)]);
}

// The newest SHORT_LEN samples (the block just completed), for band_snr()
// and the noise.
void AudioSpectrum::short_transform()
{
	const double *x = circ.data() + FFT_LEN - SHORT_LEN;
	for (int i = 0; i < SHORT_LEN; i++) sbuf[i] = std::complex<double>(x[i] * swin[i], 0.0);
	sfft->ComplexFFT(sbuf.data());
	std::vector<double> &r = rows[row_at];
	for (int k = 0; k <= SHORT_LEN / 2; k++) r[k] = std::norm(sbuf[k]);
	// the same samples again for the noise, in its own window (noise_floor.h)
	for (int i = 0; i < SHORT_LEN; i++) sbuf[i] = std::complex<double>(x[i] * nwin[i], 0.0);
	sfft->ComplexFFT(sbuf.data());
	for (int k = NOISE_LO; k <= NOISE_HI; k++) nrow[k - NOISE_LO] = std::norm(sbuf[k]);
	own.add_row(nrow.data(), (int)nrow.size());
	row_noise[row_at] = noise_ms_per_hz();
	row_at = (row_at + 1) % ROWS;
	if (rows_n < ROWS) rows_n++;
	rows_made++;
}

// White noise of mean square D per hertz (0 to 4000 Hz) has a mean square
// of 4000 D: a short transform's bin holds that times the sum of its window's
// squares (the noise's window or band_snr's), a long one's that times
// (2 / FFT_LEN)^2 and the sum of its own.
double AudioSpectrum::noise_ms_per_hz() const
{
	if (ext_noise > 0) return ext_noise;
	const double b = own.bin_power();
	return b > 0 ? b / (RATE / 2.0 * nwsum2) : 0.0;
}

double AudioSpectrum::noise_density() const
{
	const double vscale = 2.0 / FFT_LEN;
	return noise_ms_per_hz() * (RATE / 2.0) * vscale * vscale * lwsum2;
}

bool AudioSpectrum::band_snr(double f0, double bw, double span_s, double &snr, double &sigma) const
{
	if (!(ext_noise > 0) && !own.known()) return false;
	if (rows_n == 0) return false;
	const double df = (double)RATE / SHORT_LEN;
	// every bin whose centre is within half a bin of the band
	int lo = (int)std::ceil((f0 - bw / 2) / df - 0.5), hi = (int)std::floor((f0 + bw / 2) / df + 0.5);
	if (hi < lo) lo = hi = (int)std::lround(f0 / df);
	lo = std::max(lo, 1);
	hi = std::min(hi, SHORT_LEN / 2 - 1);
	if (hi < lo) return false;
	const int k_n = hi - lo + 1;
	const int t_n = std::max(1, std::min(rows_n, (int)std::lround(span_s * RATE / SHORT_LEN)));
	// each row against the noise when it was made: a bin's mean power on
	// noise alone is that times 4000 and the sum of the window's squares
	double s = 0, d = 0;
	for (int t = 0; t < t_n; t++) {
		const int at = (row_at - 1 - t + ROWS) % ROWS;
		for (int k = lo; k <= hi; k++) s += rows[at][k];
		d += row_noise[at];
	}
	const double mu = d / t_n * (RATE / 2.0) * swsum2;
	if (!(mu > 0)) {   // digital silence (a clean recording): any power is a signal
		snr = s > 0 ? 1e9 : 0.0;
		sigma = NOISE_ERR;
		return true;
	}
	snr = s / (k_n * t_n * mu) - 1.0;
	// The sum's variance on noise: rows independent, bins within a row
	// correlated as rho2 says.
	double c = 0;
	for (int m = -(k_n - 1); m <= k_n - 1; m++) {
		const int am = m < 0 ? -m : m;
		if (am < (int)rho2.size()) c += (k_n - am) * rho2[am];
	}
	const double sd = std::sqrt(c / t_n) / k_n;
	sigma = std::sqrt(sd * sd + NOISE_ERR * NOISE_ERR);
	return true;
}

// Mean power per hertz from centre - bw/2 to centre + bw/2, both ends in
// (fldigi's waterfall::powerDensity).
double AudioSpectrum::power_density(double f0, double bw) const
{
	int lo = (int)(f0 - bw / 2), hi = (int)(f0 + bw / 2);
	if (lo < 0 || hi > SPAN) return 0.0;
	double s = 0;
	for (int i = lo; i <= hi; i++) s += pwr[i];
	return s / (bw + 1);
}

// fldigi's waterfall::powerDensityMaximum, around centre: AFC's peak search.
double AudioSpectrum::peak(double centre_hz, int nbands, const int (*bw)[2]) const
{
	const int carrier = (int)centre_hz;
	if (nbands < 1) return carrier;
	std::vector<int> fmax(nbands, carrier);
	std::vector<double> pnbw(nbands, 0.0);
	for (int i = 0; i < nbands; i++) {
		int lo = carrier + bw[i][0]; if (lo <= 0) lo = 0;
		int hi = carrier + bw[i][1]; if (hi > SPAN) hi = SPAN;
		double mx = 0;
		for (int n = lo; n < hi; n++) {
			double p = power(n);
			if (p > mx) { mx = p; fmax[i] = n; }
			pnbw[i] += p;
		}
		if (pnbw[i] == 0) return carrier;
	}
	int fmid = 0;
	double total = 0;
	for (int i = 0; i < nbands; i++) total += pnbw[i];
	for (int i = 0; i < nbands; i++) fmid += fmax[i] * pnbw[i] / total;
	return fmid;
}

} // namespace simpledigi
