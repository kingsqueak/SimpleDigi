// iq.h -- wideband IQ input (docs/INTERFACE.md section 3b, docs/PROTOCOL.md
// "Wideband IQ input"). Three pieces, all plain DSP with no fldigi types:
//
//   IqBlanker     an optional noise blanker on the radio's IQ, ahead of the
//                 decimator, on the TCI thread.
//   IqDecimator   the radio's IQ (48 kHz, or another whole multiple of 16 kHz
//                 up to 1536 kHz) to 16 kHz complex, on the TCI thread. The
//                 window is a segment of the radio's stream: set_shift()
//                 picks where, as an offset from the stream's centre, so
//                 moving the window never retunes the radio. Flat to about 5 kHz,
//                 and what lies above 11.5 kHz is 100 dB down before it can
//                 fold back into the 9 kHz window.
//   IqSpectrum    the spectrum of the 9 kHz window, 1 Hz bins from -4500 to
//                 +4499 Hz around the centre (stream 1), on the modem thread.
//                 Its byte scale runs from REF_DB down: an IQ stream's noise
//                 in a 1 Hz bin lies far below that of demodulated audio.
//   IqNoise       the noise across the window, for every decoder's squelch
//                 (host/noise_floor.h), on the modem thread.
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
#include <cmath>
#include <cstddef>
#include <vector>
#include "noise_floor.h"

namespace iq {

enum {
	RATE = 16000,        // complex rate after the decimator
	SPAN_HZ = 9000,      // the window: -4500 to +4500 around the centre
	HALF_SPAN_HZ = 4500,
	AUDIO_RATE = 8000,   // what the channel hands the decoder
	AUDIO_HZ = 4000,     // the channel's audio: 0 to 4000 Hz above its dial
	// The highest IQ rate taken. Some servers send at the radio's own rate
	// whatever is asked for (SimpleHPSDR: 48 kHz to 1536 kHz, the ANAN's
	// Protocol 2 ladder), so the engine takes what comes.
	MAX_RATE = 1536000
};

// The noise blanker (code review 2026-12-07, IQ#7): clicks (ignition,
// electric fences, switching supplies) taken out of the radio's stream at its
// own rate, before any filter here spreads them. At 48 kHz a click is a sample
// or two; the decimator would smear it over a millisecond and a decoder's
// narrow filter over tens.
//
// A click is a run of samples whose power stands level_db or more above the
// stream's average power (20 ms, taken over the samples not blanked), no
// longer than MAX_US. A longer run is a signal, a station keying up: it is
// never blanked, and the average follows it. Nothing is blanked in the
// first AVG_MS / 4 (the average is the plain mean of what has come, until
// AVG_MS of it has). The output is the input
// delayed by delay() samples, so that a click is known whole before any of
// it leaves; it is blanked from ADV_US before it to HANG_US after it, faded
// out and in over RAMP_US. Gaps of up to HANG_US + RAMP_US inside a run (a click's
// ringing in the radio's own filters) do not end it.
//
// The whole stream is blanked, so a strong station anywhere in it loses
// those moments too, and a click must stand above the strongest stations'
// sum: it helps most on a quiet band with a noisy neighbour. Off by default.
class IqBlanker {
public:
	enum { MAX_US = 300, ADV_US = 50, HANG_US = 50, RAMP_US = 10, AVG_MS = 20 };
	// The stream's rate; the delay line is cleared. 0: off (process does nothing).
	void set_rate(int rate);
	int rate() const { return in_rate; }
	// How far a sample's power must stand above the average, dB.
	void set_level(double db) { thr = pow(10.0, db / 10.0); level = db; }
	double get_level() const { return level; }
	// n complex samples, I and Q interleaved, blanked in place: what comes out
	// is the input of delay() samples before (zeros at the start).
	void process(float *iq, size_t n);
	size_t delay() const { return len; }
	void reset();
	// Samples blanked (whole or in part) and seen, since set_rate or reset.
	unsigned long long blanked() const { return n_blanked; }
	unsigned long long seen() const { return n_seen; }
private:
	void mark(unsigned long long from, unsigned long long to);
	int in_rate = 0;
	size_t len = 0, adv = 0, hang = 0, ramp = 0, maxw = 0;
	double level = 15, thr = 31.6, avg = 0, a = 0;
	unsigned long long n_avg = 0;   // samples the average has taken
	std::vector<float> ring;   // the delay line: I, Q
	std::vector<float> gate;   // each sample's gain on the way out, 0 to 1
	unsigned long long t = 0;  // the number of samples taken in
	bool in_run = false, run_long = false;
	unsigned long long run_start = 0, last_over = 0;
	unsigned long long n_blanked = 0, n_seen = 0;
};

class IqDecimator {
public:
	// False when rate is not a whole multiple of RATE from 48 kHz to MAX_RATE.
	bool set_rate(int rate);
	int rate() const { return in_rate; }
	// The window's centre, Hz from the stream's centre: the input is mixed
	// down by this much before it is filtered. Keep |hz| within
	// max_shift(rate), where the radio's own filters leave the stream clean.
	void set_shift(double hz);
	double shift() const { return shift_hz; }
	static double max_shift(int rate) { return 0.45 * rate - HALF_SPAN_HZ; }
	// n complex samples in, appended to out (interleaved).
	void process(const float *iq, size_t n, std::vector<float> &out);
	void reset();
private:
	int in_rate = 0, factor = 0, phase = 0;
	double shift_hz = 0, nco_r = 1, nco_i = 0, step_r = 1, step_i = 0;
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
	// The level byte 255 stands for (dBFS); one step is 0.5 dB, so a row
	// covers REF_DB down to REF_DB - 127.5.
	static constexpr double REF_DB = -40.0;
private:
	std::vector<float> ring;   // the last FFT samples, interleaved
	size_t pos = 0, since = 0, filled = 0;
	std::vector<double> window;
	double norm = 1;
};

// The noise across the window (code review 2026-12-07, IQ#5): measured
// under the signals (host/noise_floor.h) in transforms of LEN samples (64
// ms, Blackman-Harris, no overlap) from -LIMIT_HZ to +LIMIT_HZ, where the decimator
// is flat. Across 8.8 kHz a few stations hide much less of the noise than
// they do in one decoder's 4 kHz. On HF the noise is about level across
// 9 kHz, so this is the noise in every channel of the window.
class IqNoise {
public:
	enum { LEN = 1024, LIMIT_HZ = 4400 };
	IqNoise();
	// n complex samples at RATE.
	void feed(const float *iq, size_t n);
	void reset();
	// The noise's mean square per hertz in an IqChannel's audio (0 to 4000 Hz,
	// before any gain); 0: not known yet. Complex noise of mean square s is
	// s / RATE per hertz across the window; a channel keeps 4 kHz of it and
	// its real part half of that, over 4 kHz of audio: s / (2 RATE) per hertz.
	double audio_ms_per_hz() const;
private:
	std::vector<double> window, buf, row;
	std::vector<float> acc;
	double wsum2 = 0;
	simpledigi::NoiseFloor floor;
};

class IqChannel {
public:
	IqChannel();
	// The channel's offset: its dial's distance from the window's centre, Hz.
	// The audio frequency a in the output is the RF frequency centre + offset + a.
	void set_offset(double hz) { offset = hz; }
	double get_offset() const { return offset; }
	// The passband, in the channel's audio: centre_hz +- width_hz / 2, kept
	// within 0 to AUDIO_HZ (code review 2026-12-07, IQ#6: a width to suit the
	// mode). What lies outside is filtered out before the audio is made, so a
	// strong station there never reaches the decoder. The default, (2000,
	// 4000), is the whole channel. The filter is the whole channel's low-pass
	// moved to the passband (complex taps), so a new centre or width swaps
	// one filter for another that passes a signal inside both the same way:
	// its audio does not jump.
	void set_band(double centre_hz, double width_hz);
	double band_centre() const { return centre; }
	double band_width() const { return width; }
	// n complex samples at RATE in, n / 2 real samples at AUDIO_RATE appended to out.
	void process(const float *iq, size_t n, std::vector<float> &out);
	void reset();
private:
	double offset = 0;
	double ph_in = 0;    // the mixer's phase, in cycles
	int ph_out = 0;      // the quarter turn the audio is moved up by, 0 to 3
	double centre = AUDIO_HZ / 2.0, width = AUDIO_HZ;
	std::vector<float> taps;    // the whole channel's low-pass (real)
	std::vector<float> ctaps;   // the passband's, re and im interleaved; empty: the whole channel
	std::vector<float> hist;
	size_t at = 0;
	int odd = 0;
};

// Radix-2 complex FFT in place, interleaved re, im; n a power of two.
void fft(double *data, size_t n);

}
#endif
