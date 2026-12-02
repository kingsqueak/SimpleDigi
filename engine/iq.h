// iq.h -- wideband IQ input (docs/INTERFACE.md section 3b, docs/PROTOCOL.md
// "Wideband IQ input"). Three pieces, all plain DSP with no fldigi types:
//
//   IqDecimator   the radio's IQ (48 kHz, or another whole multiple of 16 kHz)
//                 to 16 kHz complex, on the TCI thread. Flat to about 5 kHz,
//                 and nothing above 11.5 kHz folds back into the 9 kHz window.
//   IqSpectrum    the spectrum of the 9 kHz window, 1 Hz bins from -4500 to
//                 +4499 Hz around the centre (stream 1), on the modem thread.
//   IqChannel     one decoder's channel: the stretch of the window from the
//                 channel's dial to 4 kHz above it, mixed down to the 8 kHz
//                 real audio every modem expects (upper sideband: an RF
//                 frequency f is the audio frequency f - dial), on the modem
//                 thread.
//
// Complex samples are I, Q interleaved, full scale = magnitude 1. A signal
// above the centre is at a positive frequency (I in phase, Q lagging by a
// quarter cycle); a source that is the other way round is swapped (I and Q
// exchanged) before it reaches the decimator.
#ifndef SIMPLEDIGI_IQ_H
#define SIMPLEDIGI_IQ_H
#include <cstddef>
#include <vector>

namespace iq {

enum {
	RATE = 16000,        // complex rate after the decimator
	SPAN_HZ = 9000,      // the window: -4500 to +4500 around the centre
	HALF_SPAN_HZ = 4500,
	AUDIO_RATE = 8000,   // what the channel hands the decoder
	AUDIO_HZ = 4000      // the channel's audio: 0 to 4000 Hz above its dial
};

class IqDecimator {
public:
	// False when rate is not a whole multiple of RATE from 48 kHz to 384 kHz.
	bool set_rate(int rate);
	int rate() const { return in_rate; }
	// n complex samples in, appended to out (interleaved).
	void process(const float *iq, size_t n, std::vector<float> &out);
	void reset();
private:
	int in_rate = 0, factor = 0, phase = 0;
	std::vector<float> taps;
	std::vector<float> hist;   // the last taps.size() samples, twice over (so a window is one straight run)
	size_t at = 0;
};

class IqSpectrum {
public:
	IqSpectrum();
	// n complex samples at RATE. Every HOP samples (64 ms, as the audio
	// spectrum: one row per 512 samples at 8 kHz) a row is ready.
	// Returns how many samples of iq were used before a row became ready (the
	// caller takes the row and calls again with the rest), or n when none did.
	size_t feed(const float *iq, size_t n, bool &row_ready);
	// SPAN_HZ bytes: bin k is the frequency -4500 + k Hz (k Hz to k+1 Hz);
	// one byte per 0.5 dB below 0 dBFS, as the audio spectrum.
	void row(std::vector<unsigned char> &out) const;
	void reset();
	enum { FFT = 16384, HOP = 1024 };
private:
	std::vector<float> ring;   // the last FFT samples, interleaved
	size_t pos = 0, since = 0, filled = 0;
	std::vector<double> window;
	double norm = 1;
};

class IqChannel {
public:
	IqChannel();
	// The channel's offset: its dial's distance from the window's centre, Hz.
	// The audio frequency a in the output is the RF frequency centre + offset + a.
	void set_offset(double hz) { offset = hz; }
	double get_offset() const { return offset; }
	// n complex samples at RATE in, n / 2 real samples at AUDIO_RATE appended to out.
	void process(const float *iq, size_t n, std::vector<float> &out);
	void reset();
private:
	double offset = 0;
	double ph_in = 0, ph_out = 0;   // the two mixers' phases, in cycles
	std::vector<float> taps;
	std::vector<float> hist;
	size_t at = 0;
	int odd = 0;
};

// Radix-2 complex FFT in place, interleaved re, im; n a power of two.
void fft(double *data, size_t n);

}
#endif
