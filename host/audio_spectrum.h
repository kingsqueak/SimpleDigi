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

private:
	void transform();
	std::vector<double> circ, win, pwr;   // the window's samples, its weights, power per hertz
	std::vector<std::complex<double>> buf;
	g_fft<double> *fft;
	int    fill = 0;
	bool   usb_ = true;
	double dial_ = 0;
};

} // namespace simpledigi
#endif
