// level_lift.h -- brings an IQ source's quiet channel up to the level the
// decoders were made for.
//
// fldigi's modems hold fixed small numbers against the audio: THOR and
// DominoEX floor their tone average at 1e-10, PSK-R squelches below an
// amplitude of 3e-5, CW wants a noise floor above 1e-4, SCAMP and JTTY turn
// the audio into integers. At a sound card's usual level that is harmless.
// Measured with tests/sweep.py (code review 2026-12-07, stage 8): with the
// noise at -40 dBFS PSK-R stops decoding and Feld Hell loses 10 dB; at -80
// dBFS (an IQ radio's channel as it comes) CW, Feld Hell, THOR and PSK-R
// decode nothing and SCAMP loses 18 dB. At -30 dBFS PSK-R already loses
// 0.7 dB; from -20 to -6 dBFS nothing changes.
//
// An IQ radio's channel comes at about -80 dBFS, so with an IQ source every
// decoder gets its audio through this: the noise floor is measured
// and, when it is under NOISE_DB, the audio is raised until it is there. It
// never lowers the audio: at a sound card's usual level nothing changes, and
// the same audio gives the same text as before. NOISE_DB sits 3 dB under the
// level the sweep's baseline was measured at, so that audio is not touched.
//
// The noise floor is the 20th percentile of the power over 300 to 3700 Hz
// of a 512-sample transform, so a signal in up to four fifths of the
// channel does not count as noise (a
// level set by the whole power would fall whenever a station came on, as a
// radio's AGC does, and weaker stations beside it would drop under the
// modems' numbers again); the median of the last MEDIAN_BLOCKS of those
// steadies it. Because a radio's narrow filter leaves most of that band
// empty, which would read as very quiet noise, the raise is also held so
// the audio's loudest 8 ms stay under TOTAL_DB. The gain falls at once when
// the noise rises and climbs at most RISE_DB_S a second, except the first
// time, when it goes straight to its value. The cap goes by the loudest
// 8 ms of the last HOLD_BLOCKS blocks (2 s), so it does not follow a station's
// keying or envelope as a fast AGC would; it is also checked on each block
// before that block is scaled, so a strong station that starts after a
// quiet spell never gets the quiet spell's gain.
//
// The engine puts the decoders' audio through one (Host::block) when the
// source is IQ, as does modem_decode with -iq (-nolift to leave it out); the
// recording, the monitor and the waterfall's scale stay at the source's
// level. A sound card's audio is not lifted: there a strong station starting
// over quiet noise makes the cap drop the gain by 10 dB or more at once, and
// the CW scanner, whose own thresholds depend on the level, then lost or
// garbled stations (tests/sweep/stage8.md). A sound card's level is the
// user's to set (docs/help/levels.md).
#ifndef SIMPLEDIGI_LEVEL_LIFT_H
#define SIMPLEDIGI_LEVEL_LIFT_H
#include <complex>
#include <vector>

template <typename T> class g_fft;

namespace simpledigi {

class LevelLift {
public:
	enum { RATE = 8000, FFT_LEN = 512, MEDIAN_BLOCKS = 8, HOLD_BLOCKS = 32 };
	static constexpr double NOISE_DB = -23.0;   // the noise floor (RMS over 0-4 kHz) it raises to
	static constexpr double TOTAL_DB = -10.0;   // the RMS of the loudest 8 ms it does not raise past
	static constexpr double MAX_DB = 100.0;     // the most it raises
	static constexpr double RISE_DB_S = 20.0;   // how fast the gain climbs

	LevelLift();
	~LevelLift();
	LevelLift(const LevelLift &) = delete;
	LevelLift &operator=(const LevelLift &) = delete;

	// 8 kHz audio, scaled in place. Any block length.
	void apply(double *buf, int n);
	// While held the gain stays as it is: for the quiet noise a host feeds
	// before and after a recording, which says nothing of the source.
	void hold(bool on) { held = on; }
	// The noise, measured elsewhere: its mean square over the audio's 0 to
	// 4 kHz as fed here (before this gain). For a channel too narrow to show
	// its own noise: a decoder's channel of an IQ window, whose noise is
	// measured across the window (engine/iq.h IqNoise; code review
	// 2026-12-07, IQ#6). 0: not known yet (the gain stays where it is); below
	// 0, the default: measured from this audio. The cap on the loudest 8 ms
	// still goes by this audio.
	void set_noise(double ms) { ext_noise = ms; }
	// A new source: measure again from nothing.
	void reset();
	double gain_db() const;

private:
	void measure();
	g_fft<double> *fft;
	std::vector<double> win, acc, est, loud;   // loud: each block's mean square, the last HOLD_BLOCKS
	int loud_at = 0;
	double loudest() const;
	std::vector<std::complex<double>> x;
	double wsum2 = 0;         // sum of the window's squares
	double ext_noise = -1;    // set_noise()
	double gain = 1.0;        // what is applied now
	double target = 1.0;      // where it is going
	int est_at = 0, est_n = 0;
	bool measured = false, held = false;
};

} // namespace simpledigi
#endif
