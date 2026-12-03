// txout.h -- the host's end of a transmission's audio.
//
// What fldigi's modem base class did between a modem's samples and the
// sound card, and what it sent around a transmission, is the host's work for
// a modernised modem (docs/INTERFACE.md, docs/MODERNISING.md):
//
//   the transmit level and the limiter     write()
//   the soft start and stop                soft_start(), soft_stop()
//   CW ID                                  cw_id()
//   video ID and the pretone               video_text(), pretone()
//
// A TxOutput is the transmit audio sink (TxAudio) the host puts in a
// modem's context. It has no settings of its own and reads no global: the
// host sets the fields below before a transmission. What comes out goes to
// the function the host gave it, at the modem's sample rate.
#ifndef SIMPLEDIGI_TXOUT_H
#define SIMPLEDIGI_TXOUT_H
#include <functional>
#include <string>
#include <vector>
#include "context.h"

namespace simpledigi {

class TxOutput : public TxAudio {
public:
	// Where the finished samples go: n samples, full scale 1.0.
	typedef std::function<void(const double *samples, size_t n)> Out;
	explicit TxOutput(Out out) : out(out) {}

	// ---- set by the host -------------------------------------------------
	double level_db = -6.0;        // transmit level, dB; never above 0.95 of full scale
	int    soft_start_ms = 100;    // length of the soft start and stop (fldigi: SoftStart)

	// A transmission starts: the modem's sample rate, and nothing left over
	// from the one before.
	void begin(int sample_rate);

	// ---- TxAudio: called by the modem -------------------------------------
	void write(const double *samples, int n) override;
	void soft_start(int symbol_len) override { symlen = symbol_len > 0 ? symbol_len : 1; sig_start = true; }
	void soft_stop(int symbol_len) override { symlen = symbol_len > 0 ? symbol_len : 1; sig_stop = true; }
	void soft_start_cancel() override { sig_start = false; }
	void soft_stop_cancel() override { sig_stop = false; }
	bool aborted() const override { return stop(); }

	// ---- identification: called by the host --------------------------------
	// Text in Morse at tone_hz, wpm words a minute, shaped (6 ms rise and
	// fall) and sent through write(). Characters with no Morse are left out.
	void cw_id(const std::string &text, double tone_hz, int wpm);

	// The video ID: text drawn in the waterfall around tone_hz, chars_per_row
	// characters beside each other, the rest in rows that follow.
	struct Video {
		bool   small_font = true;   // fldigi: ID_SMALL (7 rows of 5; else 14 rows of 8)
		int    chars_per_row = 1;   // videowidth
		bool   limit_500 = true;    // vidlimit: no wider than 500 Hz
		bool   limit_mode = true;   // vidmodelimit: no wider than the mode
		double mode_bandwidth = 0;  // the mode's bandwidth, for limit_mode
	};
	void video_text(const std::string &text, double tone_hz, const Video &v);
	// A steady tone of seconds at tone_hz before the transmission, for
	// amplifiers that need a carrier to switch (fldigi: pretone).
	void pretone(double seconds, double tone_hz);
	// Asked between the rows of a video ID and the characters of a CW ID:
	// true ends it there (the transmission was aborted).
	std::function<bool()> stopped;

private:
	void video_write(double *samples, int n);   // as write(), with the video ID's own level rule
	bool stop() const { return stopped && stopped(); }

	Out  out;
	int  rate = 8000;
	int  symlen = 1;
	bool sig_start = false, sig_stop = false;
	int  sig_smpl = 0;
	std::vector<double> buf;
};

} // namespace simpledigi
#endif
