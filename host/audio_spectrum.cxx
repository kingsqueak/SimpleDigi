// audio_spectrum.cxx -- see audio_spectrum.h
#include "audio_spectrum.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "gfft.h"

namespace simpledigi {

AudioSpectrum::AudioSpectrum()
	: circ(FFT_LEN, 0.0), win(FFT_LEN), pwr(SPAN + 1, 0.0), buf(FFT_LEN),
	  fft(new g_fft<double>(FFT_LEN))
{
	const double pi = 3.14159265358979323846;   // M_PI, which not every compiler defines
	for (int i = 0; i < FFT_LEN; i++) {          // Blackman
		double x = 2.0 * pi * i / (FFT_LEN - 1);
		win[i] = 0.42 - 0.5 * cos(x) + 0.08 * cos(2 * x);
	}
}

AudioSpectrum::~AudioSpectrum() { delete fft; }

void AudioSpectrum::clear()
{
	std::fill(circ.begin(), circ.end(), 0.0);
	std::fill(pwr.begin(), pwr.end(), 0.0);
	fill = 0;
}

void AudioSpectrum::feed(const double *sig, int len)
{
	for (int n = 0; n < len; n++) {
		circ[FFT_LEN - BLOCK + fill] = sig[n];
		if (++fill < BLOCK) continue;
		transform();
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
