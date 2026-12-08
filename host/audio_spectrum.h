// audio_spectrum.h -- the host's spectrum of the audio its decoders hear.
//
// A modem asks it for power at a frequency (squelch, S/N, AFC, signal
// search): the Spectrum service of its context (modems/base/context.h). The
// engine also sends it to clients as the waterfall (spectrum frames).
//
// fldigi computed this in its waterfall widget, and the shim kept a stand-in
// of that widget (the global `wf`) until S4e. This is the same arithmetic,
// owned by a host: the engine has one for the audio all its decoders share,
// modem_decode has its own. Nothing here is global.
//
// The numbers, as fldigi's: 8 kHz audio in blocks of 512 samples; each block
// moves a window of the last 8192 samples on, which is weighted (Blackman),
// scaled by 2/8192 and transformed; power is |X|^2 at the bin nearest each
// whole hertz from 1 to 3999 Hz (about 0.98 Hz a bin), so a full-scale sine
// reads 0.42^2 (-7.54 dB). What a modem reads is true of the blocks before
// the one it is decoding: the host feeds the block here after the modems.
#ifndef SIMPLEDIGI_AUDIO_SPECTRUM_H
#define SIMPLEDIGI_AUDIO_SPECTRUM_H
#include <complex>
#include <vector>
#include "context.h"
#include "noise_floor.h"

template <typename T> class g_fft;

namespace simpledigi {

class AudioSpectrum : public Spectrum {
public:
	enum {
		RATE = 8000,      // audio in, samples a second
		FFT_LEN = 8192,   // the window transformed
		BLOCK = 512,      // samples between transforms
		SPAN = 4000,      // power is known for 0 < hz < SPAN (fldigi's IMAGE_WIDTH)
	};

	AudioSpectrum();
	~AudioSpectrum();
	AudioSpectrum(const AudioSpectrum &) = delete;
	AudioSpectrum &operator=(const AudioSpectrum &) = delete;

	// Audio in, 8 kHz. A transform is made after every BLOCK samples.
	void feed(const double *samples, int n);
	// Back to silence: no power anywhere until BLOCK samples have come.
	void clear();
	// The radio the audio came from: its sideband and dial (0: not known).
	void set_usb(bool on) { usb_ = on; }
	void set_dial(double hz) { dial_ = hz; }

	// Spectrum, for the modems
	int    span_hz() const override { return SPAN; }
	double power(int hz) const override { return (hz > 0 && hz < SPAN) ? pwr[hz] : 0.0; }
	double power_density(double centre_hz, double bandwidth_hz) const override;
	double peak(double centre_hz, int nbands, const int (*bands)[2]) const override;
	bool   usb() const override { return usb_; }
	double dial_hz() const override { return dial_; }
	double noise_density() const override;
	bool   band_snr(double centre_hz, double bw_hz, double span_s, double &snr, double &sigma) const override;
	long   measurements() const override { return rows_made; }
	bool   measures_noise() const override { return true; }

	// The noise, measured elsewhere: its mean square per hertz in the audio
	// as fed here (one-sided, 0 to 4000 Hz). The engine gives it for an IQ
	// source, measured across the whole window (engine/iq.h IqNoise). 0: the
	// noise is measured from this audio (300 to 3700 Hz).
	void set_noise(double ms_per_hz) { ext_noise = ms_per_hz; }
	// The noise as used now, the same way; 0: not known yet, or digital silence.
	double noise_ms_per_hz() const;

	// The short transforms behind band_snr(): 512 samples (64 ms), Hann, one
	// per block and no overlap, so that each is independent of the last;
	// ROWS of them (8 s) are kept.
	enum { SHORT_LEN = 512, ROWS = 128 };

private:
	void transform();
	void short_transform();
	std::vector<double> circ, win, pwr;   // the window's samples, its weights, power per hertz
	std::vector<std::complex<double>> buf;
	g_fft<double> *fft;
	int    fill = 0;
	bool   usb_ = true;
	double dial_ = 0;
	// short transforms: the window, |X|^2 of each row (SHORT_LEN / 2 + 1 bins), the newest at row_at - 1
	std::vector<double> swin, nwin;   // band_snr's window (Hann) and the noise's (noise_floor.h)
	std::vector<std::vector<double>> rows;
	std::vector<double> nrow;
	// The noise (noise_ms_per_hz()) as it was when each row was made: band_snr()
	// holds a row against its own. The level of what is fed here may change
	// (an IQ source's lift moves by a dB or so on steady noise), and over a
	// wide band and seconds a dB is many sigma: 8PSK250 over IQ printed 365
	// characters a minute from noise while the rows were held against
	// the current figure.
	std::vector<double> row_noise;
	std::vector<std::complex<double>> sbuf;
	g_fft<double> *sfft;
	std::vector<double> rho2;   // |correlation|^2 of two bins m apart on noise (the window's), m = 0, 1, ...
	double swsum2 = 0, lwsum2 = 0, nwsum2 = 0;   // sum of the squares of the short, the long and the noise's window
	int    row_at = 0, rows_n = 0;
	long   rows_made = 0;
	NoiseFloor own;
	double ext_noise = 0;
};

} // namespace simpledigi
#endif
